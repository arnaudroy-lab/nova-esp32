#include "net.h"
#include "audio.h"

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
#include "cJSON.h"
#include "esp_wifi.h"
#include "face.h"
#include "hermes.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "presence.h"
#include "release.h"
#include "reminder.h"
#include <sys/time.h>
#include "settings.h"
#include "theme.h"
#include "update.h"
#include "esp_app_desc.h"
#include "voice.h"
#include "wake.h"
#include "web_page.h"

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
// La liste sert à la tâche réseau et au serveur web.
static wifi_list_t s_nets;
static SemaphoreHandle_t s_nets_lock;
// Vrai si le portail s'est ouvert faute de réseau, pas à la demande de l'utilisateur.
static bool s_portal_fallback;
static char s_ap_pass[AP_PASS_LEN + 1];
// Code demandé par la page sur le réseau de la maison : celui choisi, sinon le code tiré au démarrage.
static char s_access[SETTINGS_ACCESS_MAX + 1];
static bool s_access_custom;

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

// Sur le Wi-Fi de la maison, tout l'appartement voit la page : le code de l'écran est exigé. Sur le
// Wi-Fi « Nova », le mot de passe du point d'accès suffit déjà. s_online couvre l'instant où la
// maison est retrouvée alors que le portail n'est pas encore fermé.
static void load_access(void)
{
    s_access_custom = settings_load_access(s_access, sizeof(s_access)) == ESP_OK && s_access[0] != '\0';
    if (!s_access_custom) {
        strlcpy(s_access, s_ap_pass, sizeof(s_access));
    }
}

static bool need_code(void)
{
    return !s_setup || s_online;
}

// Le code voyage dans chaque formulaire plutôt que dans un cookie ou l'authentification du
// navigateur : un site tiers ne peut donc pas envoyer un formulaire à notre place.
static bool code_ok(const char *body)
{
    if (!need_code()) {
        return true;
    }
    // Une place de plus que le maximum : une saisie trop longue ne doit pas passer une fois tronquée.
    char code[SETTINGS_ACCESS_MAX + 2];
    form_value(body, "code", code, sizeof(code));
    if (strcmp(code, s_access) == 0) {
        return true;
    }
    // Le serveur traite une requête à la fois : la pause borne le rythme des essais.
    vTaskDelay(pdMS_TO_TICKS(1000));
    return false;
}

static void send_message_page(httpd_req_t *req, const char *message)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req, PAGE_HEAD "<p>");
    httpd_resp_sendstr_chunk(req, message);
    httpd_resp_sendstr_chunk(req, "</p></header>" PAGE_TAIL);
    httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t send_code_form(httpd_req_t *req, const char *message)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req, PAGE_HEAD "<p>");
    httpd_resp_sendstr_chunk(req, message);
    httpd_resp_sendstr_chunk(req,
                             "</p></header><section><form method=\"post\" action=\"/open\">"
                             "<label>Ton mot de passe, ou le code affiché sur l'écran sous le volume"
                             "<input name=\"code\" type=\"password\" maxlength=\"32\" autocomplete=\"current-password\"></label>"
                             "<button type=\"submit\">Ouvrir</button></form></section>" PAGE_TAIL);
    return httpd_resp_sendstr_chunk(req, NULL);
}

#define NETWORKS_SIZE 4096

// code est vide sur le Wi-Fi de réglage ; sinon il repart avec chaque formulaire.
static esp_err_t send_settings_page(httpd_req_t *req, const char *code)
{
    // Un mot de passe choisi peut contenir des guillemets : échappé, au pire six caractères chacun.
    char hidden[260] = "";
    if (code[0] != '\0') {
        char safe[SETTINGS_ACCESS_MAX * 6 + 8];
        html_escape(code, safe, sizeof(safe));
        snprintf(hidden, sizeof(hidden), "<input type=\"hidden\" name=\"code\" value=\"%s\">", safe);
    }
    char *networks = calloc(1, NETWORKS_SIZE);
    if (networks == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
        return ESP_FAIL;
    }
    append_networks(networks, NETWORKS_SIZE);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    // Le bouton montre l'état réel au chargement.
    const char *controls = wake_enabled() ? PAGE_CONTROLS("1", "Hey Nova : activé")
                                          : PAGE_CONTROLS("0", "Hey Nova : désactivé");
    static const char *const theme_pages[] = { PAGE_THEME(" selected", "", ""), PAGE_THEME("", " selected", ""),
                                               PAGE_THEME("", "", " selected") };
    const int theme = theme_mode() <= FESTIVE_NEVER ? (int)theme_mode() : 0;
    const char *parts[] = { PAGE_HEAD, controls, PAGE_EMOTIONS, theme_pages[theme], PAGE_SETUP, hidden, networks, PAGE_FIELDS,
                            hidden, PAGE_ACCESS, hidden, PAGE_UPDATE, esp_app_get_description()->version,
                            PAGE_UPDATE_FILE, PAGE_SCRIPT PAGE_TAIL };
    esp_err_t err = ESP_OK;
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]) && err == ESP_OK; i++) {
        // Un morceau vide terminerait la réponse.
        if (parts[i][0] != '\0') {
            err = httpd_resp_sendstr_chunk(req, parts[i]);
        }
    }
    free(networks);
    return err == ESP_OK ? httpd_resp_sendstr_chunk(req, NULL) : err;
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

static esp_err_t page_get(httpd_req_t *req)
{
    return need_code() ? send_code_form(req, "Réglages de Nova.") : send_settings_page(req, "");
}

static esp_err_t open_post(httpd_req_t *req)
{
    char body[160];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return send_code_form(req, "Code incorrect.");
    }
    return send_settings_page(req, need_code() ? s_access : "");
}

static esp_err_t password_post(httpd_req_t *req)
{
    char body[320];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return send_code_form(req, "Code incorrect.");
    }
    char pass[SETTINGS_ACCESS_MAX + 2];
    char reset[2];
    form_value(body, "newpass", pass, sizeof(pass));
    if (form_value(body, "reset", reset, sizeof(reset))) {
        pass[0] = '\0';
    } else {
        bool valid = strlen(pass) >= SETTINGS_ACCESS_MIN && strlen(pass) <= SETTINGS_ACCESS_MAX;
        for (const char *c = pass; valid && *c; c++) {
            valid = *c >= 0x20 && *c < 0x7F;
        }
        if (!valid) {
            send_message_page(req, "Refusé : 8 à 32 caractères, sans accents. Reviens en arrière.");
            return ESP_OK;
        }
    }
    if (settings_save_access(pass) != ESP_OK) {
        send_message_page(req, "Enregistrement impossible.");
        return ESP_OK;
    }
    load_access();
    send_message_page(req, s_access_custom ? "Mot de passe enregistré. Recharge la page pour l'utiliser."
                                           : "Retour au code affiché sur l'écran. Recharge la page.");
    return ESP_OK;
}

// Les états de conversation et d'erreur restent réservés à la voix.
static const struct {
    const char *name;
    face_state_t state;
    int duration_ms;
} k_emotions[] = {
    { "happy", FACE_HAPPY, 4000 },   { "sad", FACE_SAD, 4000 },       { "surprised", FACE_SURPRISED, 3000 },
    { "angry", FACE_ANGRY, 4000 },   { "sleepy", FACE_SLEEPY, 6000 }, { "confused", FACE_CONFUSED, 4000 },
    { "love", FACE_LOVE, 4000 },     { "dizzy", FACE_DIZZY, 3000 },   { "sulk", FACE_SULK, 5000 },
    { "upside", FACE_UPSIDE, 4000 }, { "yawn", FACE_YAWN, 1400 },     { "wink", FACE_WINK, 1200 },
};

static esp_err_t emotion_post(httpd_req_t *req)
{
    char body[192];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char name[16];
    form_value(body, "name", name, sizeof(name));
    for (size_t i = 0; i < sizeof(k_emotions) / sizeof(k_emotions[0]); i++) {
        if (strcmp(name, k_emotions[i].name) != 0) {
            continue;
        }
        bool done = false;
        if (lvgl_port_lock(200)) {
            done = face_react(k_emotions[i].state, k_emotions[i].duration_ms);
            // Rallume l'écran en veille ; pour « Sommeil », un réveil ferait bâiller aussitôt.
            if (done && k_emotions[i].state != FACE_SLEEPY) {
                face_note_activity();
            }
            lvgl_port_unlock();
        }
        if (!done) {
            httpd_resp_set_status(req, "409 Conflict");
        }
        return httpd_resp_sendstr(req, done ? "ok" : "occupée");
    }
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "émotion inconnue");
}

static esp_err_t action_post(httpd_req_t *req)
{
    char body[192];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char name[16];
    form_value(body, "name", name, sizeof(name));
    if (strcmp(name, "voice_on") == 0 || strcmp(name, "voice_off") == 0) {
        const bool enabled = strcmp(name, "voice_on") == 0;
        // Enregistré : un micro coupé doit le rester après une coupure de courant.
        if (settings_save_wake(enabled) != ESP_OK) {
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
        }
        wake_set_enabled(enabled);
        return httpd_resp_sendstr(req, "ok");
    }
    // Thème de fête : « theme_auto », « theme_on » ou « theme_off ».
    static const char *const themes[] = { "theme_auto", "theme_on", "theme_off" };
    for (int i = 0; i < 3; i++) {
        if (strcmp(name, themes[i]) == 0) {
            if (theme_set_mode((festive_mode_t)i) != ESP_OK) {
                return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
            }
            return httpd_resp_sendstr(req, "ok");
        }
    }
    if (strcmp(name, "sleep") == 0) {
        face_state_t state = FACE_IDLE;
        if (lvgl_port_lock(200)) {
            state = face_get_state();
            lvgl_port_unlock();
        }
        if (state == FACE_LISTENING || state == FACE_THINKING || state == FACE_SPEAKING) {
            httpd_resp_set_status(req, "409 Conflict");
            return httpd_resp_sendstr(req, "occupée");
        }
        presence_sleep();
        return httpd_resp_sendstr(req, "ok");
    }
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "action inconnue");
}

static esp_err_t chat_post(httpd_req_t *req)
{
    // 200 caractères accentués ou emoji tiennent ici une fois encodés pour le formulaire.
    char body[2600];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char question[VOICE_QUESTION_MAX + 1];
    form_value(body, "text", question, sizeof(question));
    if (question[0] == '\0') {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "question vide");
    }
    if (!voice_can_talk()) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "voix indisponible");
    }
    if (!voice_ask_text(question)) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "occupée");
    }
    return httpd_resp_sendstr(req, "ok");
}

static esp_err_t reminders_post(httpd_req_t *req)
{
    char body[1024];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char text[ALARMS_TEXT_MAX + 4];
    form_value(body, "text", text, sizeof(text));
    char op[8];
    char value[8];
    form_value(body, "op", op, sizeof(op));
    bool ok = true;
    if (strcmp(op, "timer") == 0) {
        form_value(body, "minutes", value, sizeof(value));
        ok = reminder_add_timer(atoi(value) * 60, text) != 0;
    } else if (strcmp(op, "alarm") == 0) {
        // Le champ « heure » envoie HH:MM.
        form_value(body, "time", value, sizeof(value));
        int hour = -1;
        int minute = -1;
        char flag[4];
        const bool daily = form_value(body, "daily", flag, sizeof(flag));
        const bool bulletin = form_value(body, "bulletin", flag, sizeof(flag));
        ok = sscanf(value, "%d:%d", &hour, &minute) == 2 &&
             reminder_add_alarm(hour, minute, daily, text, bulletin) != 0;
    } else if (strcmp(op, "city") == 0) {
        ok = reminder_set_city(text);
    } else if (strcmp(op, "delete") == 0) {
        form_value(body, "id", value, sizeof(value));
        reminder_remove(atoi(value));
    } else if (strcmp(op, "stop") == 0) {
        reminder_stop();
    }
    if (!ok) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "refusé");
    }
    char *list = reminder_json();
    if (list == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
    }
    httpd_resp_set_type(req, "application/json");
    const esp_err_t err = httpd_resp_sendstr(req, list);
    free(list);
    return err;
}

// Gestion des réseaux connus. Les mots de passe ne repartent jamais vers la page.
static esp_err_t networks_post(httpd_req_t *req)
{
    char body[768];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char op[8];
    char ssid[SETTINGS_SSID_MAX + 1];
    char pass[SETTINGS_PASS_MAX + 1];
    form_value(body, "op", op, sizeof(op));
    form_value(body, "ssid", ssid, sizeof(ssid));
    form_value(body, "pass", pass, sizeof(pass));

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "actuel", s_online ? s_saved_ssid : "");
    xSemaphoreTake(s_nets_lock, portMAX_DELAY);
    bool changed = false;
    if (strcmp(op, "add") == 0) {
        // Liste pleine : on refuse plutôt que d'effacer un réseau sans le dire.
        changed = (wifi_list_count(&s_nets) < WIFI_LIST_MAX || wifi_list_find(&s_nets, ssid) != NULL) &&
                  wifi_list_put(&s_nets, ssid, pass);
        if (!changed) {
            cJSON_AddTrueToObject(root, "refus");
        }
    } else if (strcmp(op, "delete") == 0) {
        changed = wifi_list_remove(&s_nets, ssid);
    }
    if (changed) {
        settings_save_networks(&s_nets);
        s_have_sta = wifi_list_count(&s_nets) > 0;
    }
    cJSON *names = cJSON_AddArrayToObject(root, "liste");
    for (int i = 0; i < wifi_list_count(&s_nets); i++) {
        cJSON_AddItemToArray(names, cJSON_CreateString(s_nets.items[i].ssid));
    }
    xSemaphoreGive(s_nets_lock);
    memset(pass, 0, sizeof(pass));
    memset(body, 0, sizeof(body));

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
    }
    httpd_resp_set_type(req, "application/json");
    const esp_err_t err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

// Recherche et installation d'une release GitHub. L'adresse du fichier n'est jamais fournie par la page.
static esp_err_t release_post(httpd_req_t *req)
{
    char body[192];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char op[8];
    form_value(body, "op", op, sizeof(op));
    if ((strcmp(op, "check") == 0 && !release_check()) || (strcmp(op, "install") == 0 && !release_install())) {
        httpd_resp_set_status(req, "409 Conflict");
        return httpd_resp_sendstr(req, "occupée");
    }
    char *json = release_json();
    if (json == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
    }
    httpd_resp_set_type(req, "application/json");
    const esp_err_t err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

// Réglage de l'assistant Hermes. La clé et le jeton entrent, mais ne ressortent jamais.
static esp_err_t hermes_post(httpd_req_t *req)
{
    char body[1700];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char op[8];
    form_value(body, "op", op, sizeof(op));
    const char *error = "";
    if (strcmp(op, "clear") == 0) {
        if (hermes_clear() != ESP_OK) {
            error = "Effacement impossible.";
        }
    } else if (strcmp(op, "save") == 0) {
        // Une place de plus que le maximum : une saisie trop longue est refusée au lieu d'être tronquée.
        char url[HERMES_URL_MAX + 2];
        char key[HERMES_KEY_MAX + 2];
        char client_id[HERMES_CLIENT_ID_MAX + 2];
        char secret[HERMES_SECRET_MAX + 2];
        form_value(body, "url", url, sizeof(url));
        form_value(body, "key", key, sizeof(key));
        form_value(body, "cid", client_id, sizeof(client_id));
        form_value(body, "secret", secret, sizeof(secret));
        const esp_err_t err = hermes_save(url, key, client_id, secret);
        if (err == ESP_ERR_INVALID_ARG) {
            error = "Refusé : adresse en https sans chemin, valeurs sans espace. Nouvelle adresse : resaisis la clé.";
        } else if (err != ESP_OK) {
            error = "Enregistrement impossible.";
        }
    }
    char url[HERMES_URL_MAX + 1];
    hermes_url(url, sizeof(url));
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "url", url);
    cJSON_AddBoolToObject(root, "pret", hermes_configured());
    cJSON_AddStringToObject(root, "erreur", error);
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
    }
    httpd_resp_set_type(req, "application/json");
    const esp_err_t err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

// Onglet Paramètres : lecture, changement d'une valeur ou retour aux valeurs par défaut.
static esp_err_t prefs_post(httpd_req_t *req)
{
    char body[256];
    if (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
    }
    char op[8];
    char name[16];
    char value[8];
    form_value(body, "op", op, sizeof(op));
    form_value(body, "name", name, sizeof(name));
    form_value(body, "value", value, sizeof(value));
    prefs_t next = *settings_prefs();
    bool changed = false;
    if (strcmp(op, "set") == 0) {
        char *end = value;
        const long number = strtol(value, &end, 10);
        if (value[0] == '\0' || *end != '\0') {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "valeur");
        }
        // Le volume garde son réglage à part, enregistré par la tâche voix.
        if (strcmp(name, "volume") == 0) {
            audio_set_volume((int)number);
        } else if (prefs_set(&next, name, (int)number)) {
            changed = true;
        } else {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "valeur");
        }
    } else if (strcmp(op, "reset") == 0) {
        prefs_defaults(&next);
        changed = true;
    }
    if (changed) {
        if (settings_save_prefs(&next) != ESP_OK) {
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
        }
        presence_apply_brightness();
    }
    cJSON *root = cJSON_CreateObject();
    for (int i = 0; i < prefs_count(); i++) {
        int number;
        const char *key = prefs_item(settings_prefs(), i, &number);
        cJSON_AddNumberToObject(root, key, number);
    }
    cJSON_AddNumberToObject(root, "volume", audio_get_volume());
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "mémoire");
    }
    httpd_resp_set_type(req, "application/json");
    const esp_err_t err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

// Le code arrive dans un en-tête, le corps étant le fichier. L'en-tête est exigé même sans code :
// un autre site ne peut pas l'ajouter à une requête vers la carte.
static esp_err_t update_post(httpd_req_t *req)
{
    char body[5 + SETTINGS_ACCESS_MAX * 3 + 4] = "code=";
    if (httpd_req_get_hdr_value_str(req, "X-Nova-Code", body + 5, sizeof(body) - 5) != ESP_OK || !code_ok(body)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "code");
        return ESP_FAIL;
    }
    return update_receive(req);
}

static esp_err_t save_post(httpd_req_t *req)
{
    char body[2048];
    if (read_body(req, body, sizeof(body)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "formulaire trop long");
        return ESP_FAIL;
    }
    if (!code_ok(body)) {
        return send_code_form(req, "Code incorrect.");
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
    // Mot de passe laissé vide pour un réseau déjà connu : on reprend celui enregistré.
    if (s_pending_pass[0] == '\0') {
        xSemaphoreTake(s_nets_lock, portMAX_DELAY);
        const wifi_net_t *known = wifi_list_find(&s_nets, s_pending_ssid);
        if (known != NULL) {
            strlcpy(s_pending_pass, known->pass, sizeof(s_pending_pass));
        } else if (strcmp(s_pending_ssid, s_saved_ssid) == 0) {
            // Retiré de la liste mais toujours connecté : « Garder le réseau actuel » doit marcher.
            strlcpy(s_pending_pass, s_saved_pass, sizeof(s_pending_pass));
        }
        xSemaphoreGive(s_nets_lock);
    }
    if (s_pending_ssid[0] == '\0') {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "nom du réseau manquant");
        return ESP_FAIL;
    }

    send_message_page(req, "Enregistré. Regarde le visage.");
    xEventGroupSetBits(s_events, SAVE_BIT);
    return ESP_OK;
}

static esp_err_t forget_post(httpd_req_t *req)
{
    char body[160] = "";
    // Sur le Wi-Fi de réglage le formulaire est vide : rien à lire, et aucun code à vérifier.
    if (need_code() && (read_body(req, body, sizeof(body)) != ESP_OK || !code_ok(body))) {
        return send_code_form(req, "Code incorrect.");
    }
    xSemaphoreTake(s_nets_lock, portMAX_DELAY);
    memset(&s_nets, 0, sizeof(s_nets));
    settings_save_networks(&s_nets);
    xSemaphoreGive(s_nets_lock);
    s_have_sta = false;
    s_saved_ssid[0] = '\0';
    s_saved_pass[0] = '\0';
    s_online = false;
    send_message_page(req, "Wi-Fi oublié.");
    xEventGroupSetBits(s_events, SETUP_BIT);
    return ESP_OK;
}

// Recharger la page après une connexion redemande « /open », qui n'existe qu'en envoi de formulaire :
// on revient à l'accueil au lieu d'afficher l'erreur du serveur.
static esp_err_t go_home(httpd_req_t *req, httpd_err_code_t error)
{
    (void)error;
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/");
    return httpd_resp_send(req, NULL, 0);
}

static void start_httpd(void)
{
    if (s_httpd != NULL) {
        return;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    // La page reste ouverte en permanence : on épargne la RAM interne, rare après le Wi-Fi.
    config.stack_size = 8192;
    config.max_open_sockets = 3;
    config.max_uri_handlers = 14;
    if (httpd_start(&s_httpd, &config) != ESP_OK) {
        ESP_LOGE(TAG, "serveur de réglage indisponible");
        s_httpd = NULL;
        return;
    }
    const httpd_uri_t page = { .uri = "/", .method = HTTP_GET, .handler = page_get };
    const httpd_uri_t save = { .uri = "/save", .method = HTTP_POST, .handler = save_post };
    const httpd_uri_t forget = { .uri = "/forget", .method = HTTP_POST, .handler = forget_post };
    const httpd_uri_t open = { .uri = "/open", .method = HTTP_POST, .handler = open_post };
    httpd_register_uri_handler(s_httpd, &page);
    const httpd_uri_t emotion = { .uri = "/emotion", .method = HTTP_POST, .handler = emotion_post };
    httpd_register_uri_handler(s_httpd, &open);
    httpd_register_uri_handler(s_httpd, &emotion);
    const httpd_uri_t action = { .uri = "/action", .method = HTTP_POST, .handler = action_post };
    httpd_register_uri_handler(s_httpd, &action);
    const httpd_uri_t chat = { .uri = "/chat", .method = HTTP_POST, .handler = chat_post };
    httpd_register_uri_handler(s_httpd, &chat);
    const httpd_uri_t password = { .uri = "/password", .method = HTTP_POST, .handler = password_post };
    httpd_register_uri_handler(s_httpd, &password);
    const httpd_uri_t reminders = { .uri = "/reminders", .method = HTTP_POST, .handler = reminders_post };
    httpd_register_uri_handler(s_httpd, &reminders);
    const httpd_uri_t networks = { .uri = "/networks", .method = HTTP_POST, .handler = networks_post };
    httpd_register_uri_handler(s_httpd, &networks);
    const httpd_uri_t update = { .uri = "/update", .method = HTTP_POST, .handler = update_post };
    httpd_register_uri_handler(s_httpd, &update);
    const httpd_uri_t release = { .uri = "/release", .method = HTTP_POST, .handler = release_post };
    httpd_register_uri_handler(s_httpd, &release);
    const httpd_uri_t hermes = { .uri = "/hermes", .method = HTTP_POST, .handler = hermes_post };
    httpd_register_uri_handler(s_httpd, &hermes);
    const httpd_uri_t prefs = { .uri = "/prefs", .method = HTTP_POST, .handler = prefs_post };
    httpd_register_uri_handler(s_httpd, &prefs);
    httpd_register_uri_handler(s_httpd, &save);
    httpd_register_uri_handler(s_httpd, &forget);
    httpd_register_err_handler(s_httpd, HTTPD_405_METHOD_NOT_ALLOWED, go_home);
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
    // Le serveur reste en marche : la page est aussi servie sur le réseau de la maison.
    s_setup = false;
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
    // Pendant un redémarrage le Wi-Fi s'arrête : la reconnexion doit renoncer, pas planter la carte.
    const esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &sta);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "connexion impossible : %s", esp_err_to_name(err));
        s_connecting = false;
        return false;
    }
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

// Retient le réseau qui vient de répondre et le place en tête.
static void remember_network(const char *ssid, const char *pass)
{
    strlcpy(s_saved_ssid, ssid, sizeof(s_saved_ssid));
    strlcpy(s_saved_pass, pass, sizeof(s_saved_pass));
    xSemaphoreTake(s_nets_lock, portMAX_DELAY);
    const wifi_net_t *first = &s_nets.items[0];
    // La flash n'est réécrite que si quelque chose change.
    if (strcmp(first->ssid, ssid) != 0 || strcmp(first->pass, pass) != 0) {
        wifi_list_put(&s_nets, ssid, pass);
        settings_save_networks(&s_nets);
    }
    xSemaphoreGive(s_nets_lock);
    s_have_sta = true;
}

// Force du signal de chaque réseau connu, pour commencer par le mieux capté.
static void scan_known(const wifi_list_t *list, int8_t rssi[WIFI_LIST_MAX])
{
    memset(rssi, WIFI_LIST_UNSEEN, WIFI_LIST_MAX);
    wifi_scan_config_t scan = { 0 };
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) {
        return;
    }
    uint16_t count = 20;
    wifi_ap_record_t *records = calloc(count, sizeof(*records));
    if (records != NULL && esp_wifi_scan_get_ap_records(&count, records) == ESP_OK) {
        for (int i = 0; i < wifi_list_count(list); i++) {
            for (uint16_t j = 0; j < count; j++) {
                if (strcmp((const char *)records[j].ssid, list->items[i].ssid) == 0 && records[j].rssi > rssi[i]) {
                    rssi[i] = records[j].rssi;
                }
            }
        }
    }
    free(records);
}

// Essaie les réseaux connus jusqu'au premier qui répond.
static bool connect_known(bool announce)
{
    // Une copie : la page peut modifier la liste pendant les essais, qui durent.
    static wifi_list_t list;
    xSemaphoreTake(s_nets_lock, portMAX_DELAY);
    list = s_nets;
    xSemaphoreGive(s_nets_lock);

    int order[WIFI_LIST_MAX] = { 0 };
    int tries = wifi_list_count(&list);
    // Avec un seul réseau, chercher d'abord ne ferait que retarder le démarrage.
    if (tries > 1) {
        int8_t rssi[WIFI_LIST_MAX];
        scan_known(&list, rssi);
        tries = wifi_list_order(&list, rssi, order);
    }
    for (int i = 0; i < tries; i++) {
        const wifi_net_t *net = &list.items[order[i]];
        if (connect_sta(net->ssid, net->pass, announce)) {
            remember_network(net->ssid, net->pass);
            // Les essais manqués ont pu demander une reconnexion, devenue inutile.
            xEventGroupClearBits(s_events, RECONNECT_BIT);
            return true;
        }
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    // Ces coupures volontaires ne doivent pas relancer aussitôt un tour complet.
    xEventGroupClearBits(s_events, RECONNECT_BIT);
    return false;
}

static void retry_saved_network(void)
{
    // Quelqu'un est sur la page de réglage : on ne le coupe pas.
    wifi_sta_list_t clients;
    if (esp_wifi_ap_get_sta_list(&clients) != ESP_OK || clients.num > 0) {
        return;
    }
    if (connect_known(false)) {
        ESP_LOGI(TAG, "réseau retrouvé");
        stop_portal();
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        show_face(FACE_IDLE);
    }
}

static void net_task(void *arg)
{
    (void)arg;
    if (s_have_sta) {
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        if (connect_known(true)) {
            ESP_LOGI(TAG, "réseau connecté");
            stop_portal();
            start_httpd();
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
            // Seule la clé change, carte déjà en ligne : inutile de couper la liaison.
            if (!s_setup && s_online && strcmp(s_pending_ssid, s_saved_ssid) == 0 &&
                strcmp(s_pending_pass, s_saved_pass) == 0) {
                show_face(FACE_HAPPY);
                vTaskDelay(pdMS_TO_TICKS(1200));
                show_face(FACE_IDLE);
                continue;
            }
            // Depuis le réseau de la maison, il faut le quitter avant d'essayer le nouveau.
            if (!s_setup) {
                esp_wifi_disconnect();
                vTaskDelay(pdMS_TO_TICKS(500));
                xEventGroupClearBits(s_events, RECONNECT_BIT);
            }
            stop_portal();
            ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
            // Le réseau n'est enregistré qu'après une connexion réussie : une faute de frappe
            // ne doit pas effacer celui qui marchait.
            if (connect_sta(s_pending_ssid, s_pending_pass, true)) {
                remember_network(s_pending_ssid, s_pending_pass);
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
            if (connect_known(false)) {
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

    // Tiré après le démarrage radio, qui alimente le générateur aléatoire.
    make_ap_password();
    load_access();

    s_nets_lock = xSemaphoreCreateMutex();
    if (s_nets_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    settings_load_networks(&s_nets);
    s_have_sta = wifi_list_count(&s_nets) > 0;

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

const char *net_get_code(void)
{
    if (!s_online || s_setup || s_httpd == NULL) {
        return NULL;
    }
    // Un mot de passe choisi n'est jamais affiché : quelqu'un peut lire l'écran.
    return s_access_custom ? "personnel" : s_access;
}

bool net_is_online(void)
{
    return s_online;
}

bool net_serving(void)
{
    return s_httpd != NULL;
}

void net_wait_initial(void)
{
    // Le détecteur de réveil attend la fin du premier essai, sinon il prend la RAM du Wi-Fi.
    for (int i = 0; i < 250 && !s_online && !s_setup; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
