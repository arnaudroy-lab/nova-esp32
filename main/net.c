#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include <sys/time.h>
#include "settings.h"

static const char *TAG = "net";

#define AP_SSID "Nova"
// WPA2 exige au moins 8 caractères.
#define AP_PASS_LEN 8
#define CONNECTED_BIT BIT0
#define FAIL_BIT BIT1
#define SETUP_BIT BIT2
#define SAVE_BIT BIT3
#define RECONNECT_BIT BIT4

static EventGroupHandle_t s_events;
static httpd_handle_t s_httpd;
static TaskHandle_t s_dns_task;
static bool s_setup;
static bool s_online;
static bool s_connecting;
static int s_retries;
static char s_pending_ssid[SETTINGS_SSID_MAX + 1];
static char s_pending_pass[SETTINGS_PASS_MAX + 1];
static char s_pending_gemini[SETTINGS_KEY_MAX + 1];
static char s_saved_ssid[SETTINGS_SSID_MAX + 1];
static char s_saved_pass[SETTINGS_PASS_MAX + 1];
static bool s_have_sta;
// Vrai si le portail s'est ouvert faute de réseau, pas à la demande de l'utilisateur.
static bool s_portal_fallback;
static char s_ap_pass[AP_PASS_LEN + 1];

static void show_banner(const char *title, const char *detail)
{
    if (lvgl_port_lock(200)) {
        face_set_banner(title, detail);
        lvgl_port_unlock();
    }
}

static void show_face(face_state_t state)
{
    if (lvgl_port_lock(200)) {
        face_set_state(state);
        lvgl_port_unlock();
    }
}

// Tiré une fois par démarrage : le téléphone ne le retape pas quand le portail se rouvre après une
// erreur. Sans 0, o, 1, l ni i, qui se confondent sur un petit écran.
static void make_ap_password(void)
{
    static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
    if (s_ap_pass[0] != '\0') {
        return;
    }
    for (int i = 0; i < AP_PASS_LEN; i++) {
        s_ap_pass[i] = alphabet[esp_random() % (sizeof(alphabet) - 1)];
    }
    s_ap_pass[AP_PASS_LEN] = '\0';
}

// Le message de réglage porte le mot de passe : la voix et la batterie ne doivent pas l'effacer.
static void show_setup_info(const char *title, const char *detail)
{
    if (lvgl_port_lock(200)) {
        face_set_setup_info(title, detail);
        lvgl_port_unlock();
    }
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
}

static bool form_value(const char *body, const char *key, char *out, size_t out_len)
{
    const size_t key_len = strlen(key);
    const char *cursor = body;
    while (cursor && *cursor) {
        if (strncmp(cursor, key, key_len) == 0 && cursor[key_len] == '=') {
            cursor += key_len + 1;
            size_t n = 0;
            // On décode avant de compter : « %C3%A9 » prend six caractères pour deux octets.
            while (*cursor && *cursor != '&' && n + 1 < out_len) {
                if (*cursor == '%' && hex_value(cursor[1]) >= 0 && hex_value(cursor[2]) >= 0) {
                    out[n++] = (char)(hex_value(cursor[1]) * 16 + hex_value(cursor[2]));
                    cursor += 3;
                } else {
                    out[n++] = *cursor == '+' ? ' ' : *cursor;
                    cursor++;
                }
            }
            out[n] = '\0';
            return true;
        }
        cursor = strchr(cursor, '&');
        if (cursor) {
            cursor++;
        }
    }
    out[0] = '\0';
    return false;
}

static void html_escape(const char *in, char *out, size_t out_len)
{
    size_t n = 0;
    for (; *in && n + 6 < out_len; in++) {
        const char *rep = NULL;
        if (*in == '&') {
            rep = "&amp;";
        } else if (*in == '<') {
            rep = "&lt;";
        } else if (*in == '>') {
            rep = "&gt;";
        } else if (*in == '"') {
            rep = "&quot;";
        }
        if (rep) {
            const size_t len = strlen(rep);
            memcpy(out + n, rep, len);
            n += len;
        } else {
            out[n++] = *in;
        }
    }
    out[n] = '\0';
}

static void append_networks(char *page, size_t page_len)
{
    wifi_scan_config_t scan = { 0 };
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) {
        strlcat(page, "<p>Recherche des réseaux impossible.</p>", page_len);
        return;
    }

    uint16_t count = 12;
    wifi_ap_record_t records[12];
    if (esp_wifi_scan_get_ap_records(&count, records) != ESP_OK || count == 0) {
        strlcat(page, "<p>Aucun réseau trouvé. Saisis le nom à la main.</p>", page_len);
        return;
    }

    // Le choix vide vient en premier : sinon le navigateur envoyait le premier réseau trouvé,
    // sans mot de passe, et remplaçait le réseau de la maison.
    strlcat(page, "<label>Réseau<select name=\"ssid\">", page_len);
    strlcat(page, s_saved_ssid[0] != '\0' ? "<option value=\"\">Garder le réseau actuel</option>"
                                           : "<option value=\"\">Choisir un réseau</option>", page_len);
    for (uint16_t i = 0; i < count; i++) {
        if (records[i].ssid[0] == '\0') {
            continue;
        }
        bool seen = false;
        for (uint16_t j = 0; j < i; j++) {
            if (strcmp((char *)records[j].ssid, (char *)records[i].ssid) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }
        char safe[96];
        html_escape((char *)records[i].ssid, safe, sizeof(safe));
        char option[240];
        snprintf(option, sizeof(option), "<option value=\"%s\">%s</option>", safe, safe);
        strlcat(page, option, page_len);
    }
    strlcat(page, "</select></label>", page_len);
}

static esp_err_t page_get(httpd_req_t *req)
{
    char *page = calloc(1, 5120);
    if (page == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
        return ESP_FAIL;
    }

    strlcpy(page,
            "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
            "<title>Nova</title>"
            "<style>body{font-family:sans-serif;margin:24px;max-width:420px}"
            "label,input,select,button{display:block;width:100%;margin:8px 0;font-size:16px}"
            "button{padding:10px}</style></head><body>"
            "<h1>Nova</h1><p>Choisis le Wi-Fi de la maison.</p><form method=\"post\" action=\"/save\">",
            5120);
    append_networks(page, 5120);
    strlcat(page,
            "<label>Nom, si absent de la liste<input name=\"ssid_manual\" maxlength=\"32\"></label>"
            "<label>Mot de passe<input name=\"pass\" type=\"password\" maxlength=\"64\"></label>"
            "<label>Clé Google AI Studio pour Gemini<input name=\"gkey\" type=\"password\" maxlength=\"256\"></label>",
            5120);
    strlcat(page,
            "<p>Laisse la clé vide pour garder celle déjà enregistrée. Pour ne changer que la clé, ne touche pas au réseau.</p>"
            "<button type=\"submit\">Enregistrer</button></form>"
            "<form method=\"post\" action=\"/forget\"><button type=\"submit\">Oublier le Wi-Fi</button></form>"
            "</body></html>",
            5120);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    const esp_err_t err = httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
    free(page);
    return err;
}

static esp_err_t read_body(httpd_req_t *req, char *body, size_t body_len)
{
    if (req->content_len <= 0 || req->content_len >= (int)body_len) {
        return ESP_ERR_INVALID_SIZE;
    }
    int received = 0;
    while (received < req->content_len) {
        const int n = httpd_req_recv(req, body + received, req->content_len - received);
        if (n <= 0) {
            return ESP_FAIL;
        }
        received += n;
    }
    body[received] = '\0';
    return ESP_OK;
}

static esp_err_t save_post(httpd_req_t *req)
{
    char body[2048];
    if (read_body(req, body, sizeof(body)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "formulaire trop long");
        return ESP_FAIL;
    }

    char manual[SETTINGS_SSID_MAX + 1];
    form_value(body, "ssid", s_pending_ssid, sizeof(s_pending_ssid));
    form_value(body, "ssid_manual", manual, sizeof(manual));
    form_value(body, "pass", s_pending_pass, sizeof(s_pending_pass));
    form_value(body, "gkey", s_pending_gemini, sizeof(s_pending_gemini));
    if (manual[0] != '\0') {
        strlcpy(s_pending_ssid, manual, sizeof(s_pending_ssid));
    }
    // On peut changer seulement la clé, sans resaisir le réseau déjà connu.
    if (s_pending_ssid[0] == '\0') {
        strlcpy(s_pending_ssid, s_saved_ssid, sizeof(s_pending_ssid));
    }
    if (s_pending_pass[0] == '\0' && strcmp(s_pending_ssid, s_saved_ssid) == 0) {
        strlcpy(s_pending_pass, s_saved_pass, sizeof(s_pending_pass));
    }
    if (s_pending_ssid[0] == '\0') {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "nom du réseau manquant");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req, "<!DOCTYPE html><html lang=\"fr\"><body><p>Enregistré. Regarde le visage.</p></body></html>");
    xEventGroupSetBits(s_events, SAVE_BIT);
    return ESP_OK;
}

static esp_err_t forget_post(httpd_req_t *req)
{
    settings_clear_wifi();
    s_have_sta = false;
    s_saved_ssid[0] = '\0';
    s_saved_pass[0] = '\0';
    s_online = false;
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req, "<!DOCTYPE html><html lang=\"fr\"><body><p>Wi-Fi oublié.</p></body></html>");
    xEventGroupSetBits(s_events, SETUP_BIT);
    return ESP_OK;
}

static void start_httpd(void)
{
    if (s_httpd != NULL) {
        return;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.stack_size = 8192;
    if (httpd_start(&s_httpd, &config) != ESP_OK) {
        ESP_LOGE(TAG, "serveur de réglage indisponible");
        s_httpd = NULL;
        return;
    }
    const httpd_uri_t page = { .uri = "/", .method = HTTP_GET, .handler = page_get };
    const httpd_uri_t save = { .uri = "/save", .method = HTTP_POST, .handler = save_post };
    const httpd_uri_t forget = { .uri = "/forget", .method = HTTP_POST, .handler = forget_post };
    httpd_register_uri_handler(s_httpd, &page);
    httpd_register_uri_handler(s_httpd, &save);
    httpd_register_uri_handler(s_httpd, &forget);
}

static void stop_httpd(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}

static void dns_task(void *arg)
{
    (void)arg;
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        vTaskDelete(NULL);
        return;
    }
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    // Sans délai, la tâche resterait bloquée après la fermeture du portail.
    struct timeval timeout = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    uint8_t packet[512];
    while (s_setup) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        const int n = recvfrom(sock, packet, sizeof(packet), 0, (struct sockaddr *)&from, &from_len);
        if (n < 12) {
            continue;
        }
        // Le téléphone croit que toutes les adresses mènent à la page de réglage.
        packet[2] = 0x81;
        packet[3] = 0x80;
        packet[6] = 0;
        packet[7] = 1;
        int end = 12;
        while (end < n && packet[end] != 0) {
            end += packet[end] + 1;
        }
        end += 5;
        if (end + 16 > (int)sizeof(packet)) {
            continue;
        }
        packet[end++] = 0xC0;
        packet[end++] = 0x0C;
        packet[end++] = 0x00;
        packet[end++] = 0x01;
        packet[end++] = 0x00;
        packet[end++] = 0x01;
        packet[end++] = 0x00;
        packet[end++] = 0x00;
        packet[end++] = 0x00;
        packet[end++] = 0x1E;
        packet[end++] = 0x00;
        packet[end++] = 0x04;
        packet[end++] = 192;
        packet[end++] = 168;
        packet[end++] = 4;
        packet[end++] = 1;
        sendto(sock, packet, end, 0, (struct sockaddr *)&from, from_len);
    }
    close(sock);
    s_dns_task = NULL;
    vTaskDelete(NULL);
}

static void start_portal(void)
{
    s_setup = true;
    s_online = false;
    s_connecting = false;

    wifi_config_t ap = { 0 };
    strlcpy((char *)ap.ap.ssid, AP_SSID, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = strlen(AP_SSID);
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    // Sans mot de passe, la clé Gemini et celle de la maison circulaient en clair dans l'air.
    make_ap_password();
    strlcpy((char *)ap.ap.password, s_ap_pass, sizeof(ap.ap.password));
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    start_httpd();
    if (s_dns_task == NULL) {
        xTaskCreate(dns_task, "dns", 3072, NULL, 4, &s_dns_task);
    }

    show_face(FACE_CONFUSED);
    char detail[32];
    snprintf(detail, sizeof(detail), "Code : %s", s_ap_pass);
    // Le code s'affiche sur l'écran seulement, jamais dans le journal série.
    show_setup_info("Wi-Fi Nova, puis 192.168.4.1", detail);
    ESP_LOGI(TAG, "portail ouvert sur %s", AP_SSID);
}

static void stop_portal(void)
{
    s_setup = false;
    stop_httpd();
    show_setup_info(NULL, NULL);
}

static bool connect_sta(const char *ssid, const char *pass, bool announce)
{
    wifi_config_t sta = { 0 };
    strlcpy((char *)sta.sta.ssid, ssid, sizeof(sta.sta.ssid));
    strlcpy((char *)sta.sta.password, pass, sizeof(sta.sta.password));
    sta.sta.threshold.authmode = WIFI_AUTH_OPEN;

    s_retries = 0;
    s_connecting = true;
    xEventGroupClearBits(s_events, CONNECTED_BIT | FAIL_BIT);
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    esp_wifi_connect();

    // Une reconnexion courte ne doit pas figer le visage en réflexion.
    if (announce) {
        show_face(FACE_THINKING);
        show_banner("Connexion", ssid);
    }

    const EventBits_t bits = xEventGroupWaitBits(s_events, CONNECTED_BIT | FAIL_BIT, pdTRUE, pdFALSE, pdMS_TO_TICKS(20000));
    s_connecting = false;
    return (bits & CONNECTED_BIT) != 0;
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        // Une coupure après la connexion doit aussi faire retomber l'état en ligne.
        s_online = false;
        if (s_connecting) {
            if (s_retries < 4) {
                s_retries++;
                esp_wifi_connect();
            } else {
                xEventGroupSetBits(s_events, FAIL_BIT);
            }
        } else if (!s_setup && s_have_sta && s_events != NULL) {
            xEventGroupSetBits(s_events, RECONNECT_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_online = true;
        xEventGroupSetBits(s_events, CONNECTED_BIT);
    }
}

static void retry_saved_network(void)
{
    // Quelqu'un est sur la page de réglage : on ne le coupe pas.
    wifi_sta_list_t clients;
    if (esp_wifi_ap_get_sta_list(&clients) != ESP_OK || clients.num > 0) {
        return;
    }
    if (connect_sta(s_saved_ssid, s_saved_pass, false)) {
        ESP_LOGI(TAG, "réseau retrouvé");
        stop_portal();
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        show_face(FACE_IDLE);
    } else {
        esp_wifi_disconnect();
    }
}

static void net_task(void *arg)
{
    (void)arg;
    char ssid[SETTINGS_SSID_MAX + 1];
    char pass[SETTINGS_PASS_MAX + 1];

    if (settings_load_wifi(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK) {
        strlcpy(s_saved_ssid, ssid, sizeof(s_saved_ssid));
        strlcpy(s_saved_pass, pass, sizeof(s_saved_pass));
        s_have_sta = true;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        if (connect_sta(ssid, pass, true)) {
            ESP_LOGI(TAG, "réseau connecté");
            stop_portal();
            show_face(FACE_HAPPY);
            vTaskDelay(pdMS_TO_TICKS(1200));
            show_face(FACE_IDLE);
        } else {
            ESP_LOGW(TAG, "réseau injoignable");
            s_portal_fallback = true;
            start_portal();
        }
    } else {
        start_portal();
    }

    while (true) {
        // Après une coupure de courant, la box démarre souvent après la carte : on réessaie.
        const bool retry = s_setup && s_portal_fallback && s_have_sta;
        const EventBits_t bits = xEventGroupWaitBits(s_events, SETUP_BIT | SAVE_BIT | RECONNECT_BIT, pdTRUE, pdFALSE,
                                                     retry ? pdMS_TO_TICKS(30000) : portMAX_DELAY);
        if (bits == 0 || (retry && bits == RECONNECT_BIT)) {
            retry_saved_network();
        }
        if (bits & SETUP_BIT) {
            s_portal_fallback = false;
            esp_wifi_disconnect();
            start_portal();
        }
        if (bits & SAVE_BIT) {
            settings_save_gemini(s_pending_gemini);
            memset(s_pending_gemini, 0, sizeof(s_pending_gemini));
            stop_portal();
            ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
            // Le réseau n'est enregistré qu'après une connexion réussie : une faute de frappe
            // ne doit pas effacer celui qui marchait.
            if (connect_sta(s_pending_ssid, s_pending_pass, true)) {
                settings_save_wifi(s_pending_ssid, s_pending_pass);
                strlcpy(s_saved_ssid, s_pending_ssid, sizeof(s_saved_ssid));
                strlcpy(s_saved_pass, s_pending_pass, sizeof(s_saved_pass));
                s_have_sta = true;
                show_banner(NULL, NULL);
                show_face(FACE_HAPPY);
                vTaskDelay(pdMS_TO_TICKS(1200));
                show_face(FACE_IDLE);
            } else {
                show_face(FACE_ERROR);
                vTaskDelay(pdMS_TO_TICKS(1400));
                esp_wifi_disconnect();
                s_portal_fallback = s_have_sta;
                start_portal();
            }
        }
        if ((bits & RECONNECT_BIT) && !s_setup && s_have_sta && !s_online) {
            ESP_LOGI(TAG, "reconnexion au réseau");
            if (connect_sta(s_saved_ssid, s_saved_pass, false)) {
                show_banner(NULL, NULL);
            } else {
                show_face(FACE_CONFUSED);
                show_banner("Wi-Fi perdu", "Nouvel essai");
                vTaskDelay(pdMS_TO_TICKS(3000));
                xEventGroupSetBits(s_events, RECONNECT_BIT);
            }
        }
    }
}

esp_err_t net_start(void)
{
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    // En veille modem, la borne coupait la liaison faute de réponse aux contrôles WPA3.
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    // La pile reste en RAM interne : la lecture NVS coupe le cache, incompatible avec la PSRAM.
    if (xTaskCreate(net_task, "net", 8192, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "tâche réseau impossible");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void net_open_setup(void)
{
    if (s_events != NULL) {
        xEventGroupSetBits(s_events, SETUP_BIT);
    }
}

bool net_setup_active(void)
{
    return s_setup;
}

bool net_get_ip(char *out, size_t out_len)
{
    // Pendant le réglage la carte est joignable à l'adresse de son propre point d'accès.
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(s_setup ? "WIFI_AP_DEF" : "WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if ((!s_setup && !s_online) || netif == NULL || esp_netif_get_ip_info(netif, &info) != ESP_OK) {
        return false;
    }
    snprintf(out, out_len, IPSTR, IP2STR(&info.ip));
    return true;
}

bool net_is_online(void)
{
    return s_online;
}

void net_wait_initial(void)
{
    // Le détecteur de réveil attend la fin du premier essai, sinon il prend la RAM du Wi-Fi.
    for (int i = 0; i < 250 && !s_online && !s_setup; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
