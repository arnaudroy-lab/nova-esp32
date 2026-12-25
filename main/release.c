#include "release.h"

#include <stdio.h>
#include <string.h>

#include "board.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "net.h"
#include "reminder.h"
#include "settings.h"
#include "update.h"
#include "version.h"
#include "wake.h"

static const char *TAG = "release";

#define REPO "arnaudroy-lab/nova-esp32"
#define API_URL "https://api.github.com/repos/" REPO "/releases/latest"
// Seul un fichier publié dans ce dépôt peut être installé.
#define ASSET_PREFIX "https://github.com/" REPO "/releases/download/"
#define ASSET_NAME "nova_dot.bin"

#define JSON_MAX 49152
#define URL_MAX 256
#define NOTES_MAX 1200
// En secondes : premier essai, rythme normal, nouvel essai après un échec.
#define FIRST_CHECK_S 60
#define CHECK_PERIOD_S (24 * 3600)
#define RETRY_S 3600

typedef enum { STATE_IDLE, STATE_CHECKING, STATE_INSTALLING, STATE_RESTARTING } release_state_t;

// Partagés entre la tâche de fond et le serveur web : protégés par s_lock.
static SemaphoreHandle_t s_lock;
static release_state_t s_state;
static char s_version[32];
static char s_url[URL_MAX];
static char s_notes[NOTES_MAX + 1];
static const char *s_error = "";
static bool s_checked;
static volatile int s_progress;
static int64_t s_next_check_us;

static void set_state(release_state_t state, const char *error)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_state = state;
    s_error = error;
    xSemaphoreGive(s_lock);
}

// Réserve la place : deux téléchargements à la fois épuiseraient la RAM interne.
static bool enter(release_state_t state)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool free_slot = s_state == STATE_IDLE;
    if (free_slot) {
        s_state = state;
        s_error = "";
    }
    xSemaphoreGive(s_lock);
    return free_slot;
}

// Une liaison TLS de plus pendant une conversation ferait saccader la voix.
static bool quiet(void)
{
    if (reminder_ringing() || !lvgl_port_lock(100)) {
        return false;
    }
    const face_state_t state = face_get_state();
    lvgl_port_unlock();
    return state != FACE_LISTENING && state != FACE_THINKING && state != FACE_SPEAKING;
}

// Ouvre l'adresse en suivant les redirections : GitHub sert les fichiers depuis un autre domaine.
static esp_http_client_handle_t open_url(const char *url, int *status, int64_t *length)
{
    const esp_http_client_config_t config = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        // GitHub refuse les requêtes sans nom de client.
        .user_agent = "nova-dot",
        .timeout_ms = 15000,
        // Les adresses signées de GitHub dépassent les tampons par défaut.
        .buffer_size = 4096,
        .buffer_size_tx = 4096,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return NULL;
    }
    for (int hop = 0; hop < 5; hop++) {
        if (esp_http_client_open(client, 0) != ESP_OK) {
            break;
        }
        *length = esp_http_client_fetch_headers(client);
        *status = esp_http_client_get_status_code(client);
        if (*status != 301 && *status != 302 && *status != 307 && *status != 308) {
            return client;
        }
        if (esp_http_client_set_redirection(client) != ESP_OK ||
            esp_http_client_get_transport_type(client) != HTTP_TRANSPORT_OVER_SSL) {
            break;
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    return NULL;
}

// Coupe les notes sans casser un caractère accentué.
static void copy_notes(const char *text)
{
    size_t len = strlen(text);
    if (len > NOTES_MAX) {
        len = NOTES_MAX;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) {
            len--;
        }
    }
    memcpy(s_notes, text, len);
    s_notes[len] = '\0';
}

// Retient la version publiée si elle est plus récente et fournit bien le fichier attendu.
static bool read_release(const char *json, size_t len)
{
    cJSON *root = cJSON_ParseWithLength(json, len);
    const char *tag = cJSON_GetStringValue(cJSON_GetObjectItem(root, "tag_name"));
    if (tag == NULL) {
        cJSON_Delete(root);
        return false;
    }
    const char *url = NULL;
    cJSON *asset;
    cJSON_ArrayForEach(asset, cJSON_GetObjectItem(root, "assets")) {
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(asset, "name"));
        if (name != NULL && strcmp(name, ASSET_NAME) == 0) {
            url = cJSON_GetStringValue(cJSON_GetObjectItem(asset, "browser_download_url"));
        }
    }
    const char *notes = cJSON_GetStringValue(cJSON_GetObjectItem(root, "body"));
    const bool usable = version_newer(tag, esp_app_get_description()->version) && url != NULL &&
                        strlen(url) < URL_MAX && strncmp(url, ASSET_PREFIX, strlen(ASSET_PREFIX)) == 0;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_version[0] = s_url[0] = s_notes[0] = '\0';
    if (usable) {
        strlcpy(s_version, tag[0] == 'v' || tag[0] == 'V' ? tag + 1 : tag, sizeof(s_version));
        strlcpy(s_url, url, sizeof(s_url));
        copy_notes(notes != NULL ? notes : "");
    }
    xSemaphoreGive(s_lock);
    cJSON_Delete(root);
    return true;
}

static bool fetch_latest(void)
{
    char *json = heap_caps_malloc(JSON_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (json == NULL) {
        return false;
    }
    int status = 0;
    int64_t length = 0;
    bool ok = false;
    esp_http_client_handle_t client = open_url(API_URL, &status, &length);
    if (client != NULL) {
        if (status == 200) {
            int total = 0;
            int n = 1;
            while (n > 0 && total < JSON_MAX) {
                n = esp_http_client_read(client, json + total, JSON_MAX - total);
                total += n > 0 ? n : 0;
            }
            ok = esp_http_client_is_complete_data_received(client) && read_release(json, total);
        } else if (status == 404) {
            // Aucune release publiée : ce n'est pas une panne.
            ok = true;
        } else {
            ESP_LOGW(TAG, "GitHub répond %d", status);
        }
        esp_http_client_cleanup(client);
    }
    free(json);
    return ok;
}

static void check_task(void *arg)
{
    (void)arg;
    const bool ok = fetch_latest();
    s_next_check_us = esp_timer_get_time() + (ok ? CHECK_PERIOD_S : RETRY_S) * 1000000LL;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_checked = s_checked || ok;
    xSemaphoreGive(s_lock);
    // Une réussite silencieuse ne se distinguerait pas d'une recherche jamais lancée.
    if (ok) {
        ESP_LOGI(TAG, "recherche terminée : %s", s_version[0] != '\0' ? s_version : "à jour");
    }
    set_state(STATE_IDLE, ok ? "" : "Recherche impossible : GitHub injoignable.");
    vTaskDelete(NULL);
}

static int download(void *ctx, char *out, size_t len)
{
    // Un Wi-Fi qui hésite ne doit pas annuler le téléchargement au premier silence.
    for (int attempt = 0; attempt < 3; attempt++) {
        const int n = esp_http_client_read(ctx, out, (int)len);
        if (n != -ESP_ERR_HTTP_EAGAIN) {
            return n;
        }
    }
    return -1;
}

static void install_task(void *arg)
{
    (void)arg;
    char url[URL_MAX];
    char version[32];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strlcpy(url, s_url, sizeof(url));
    strlcpy(version, s_version, sizeof(version));
    xSemaphoreGive(s_lock);

    // Le micro se tait pour laisser le processeur et le réseau au téléchargement.
    wake_set_enabled(false);
    const char *error = "Téléchargement impossible. Rien n'a changé.";
    int status = 0;
    int64_t length = 0;
    esp_http_client_handle_t client = open_url(url, &status, &length);
    if (client != NULL && status == 200 && length > 0 && length <= INT32_MAX) {
        const update_result_t result = update_apply(download, client, (int)length, version, &s_progress);
        if (result == UPDATE_OK) {
            ESP_LOGI(TAG, "version %s installée, redémarrage", version);
            set_state(STATE_RESTARTING, "");
            if (lvgl_port_lock(200)) {
                face_set_banner("Mise à jour", "Redémarrage");
                lvgl_port_unlock();
            }
            // Le temps que la page lise l'état.
            vTaskDelay(pdMS_TO_TICKS(3000));
            board_restart();
        }
        if (result == UPDATE_NOT_NOVA || result == UPDATE_WRONG_VERSION) {
            error = "Fichier publié refusé : ce n'est pas la version annoncée.";
        }
    }
    if (client != NULL) {
        esp_http_client_cleanup(client);
    }
    wake_set_enabled(settings_load_wake());
    update_unclaim();
    set_state(STATE_IDLE, error);
    vTaskDelete(NULL);
}

bool release_check(void)
{
    if (s_lock == NULL || !net_is_online() || !quiet() || !enter(STATE_CHECKING)) {
        return false;
    }
    // Pile en RAM interne, réservée le temps de la recherche seulement.
    if (xTaskCreate(check_task, "release", 8192, NULL, 2, NULL) != pdPASS) {
        set_state(STATE_IDLE, "Mémoire insuffisante.");
        return false;
    }
    return true;
}

bool release_install(void)
{
    if (s_lock == NULL || !net_is_online() || !quiet() || !enter(STATE_INSTALLING)) {
        return false;
    }
    if (s_url[0] == '\0' || !update_claim()) {
        set_state(STATE_IDLE, "");
        return false;
    }
    s_progress = 0;
    // Pile en RAM interne obligatoire : la tâche écrit en flash.
    if (xTaskCreate(install_task, "install", 8192, NULL, 4, NULL) != pdPASS) {
        update_unclaim();
        set_state(STATE_IDLE, "Mémoire insuffisante.");
        return false;
    }
    return true;
}

bool release_available(char *version, size_t len)
{
    // L'écran existe avant ce module : sans verrou, il n'y a encore rien à signaler.
    if (s_lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool found = s_version[0] != '\0';
    strlcpy(version, s_version, len);
    xSemaphoreGive(s_lock);
    return found;
}

char *release_json(void)
{
    if (s_lock == NULL) {
        return NULL;
    }
    static const char *const names[] = { "repos", "recherche", "installation", "redemarrage" };
    cJSON *root = cJSON_CreateObject();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cJSON_AddStringToObject(root, "etat", names[s_state]);
    cJSON_AddStringToObject(root, "nouvelle", s_version);
    cJSON_AddStringToObject(root, "notes", s_notes);
    cJSON_AddStringToObject(root, "erreur", s_error);
    cJSON_AddBoolToObject(root, "verifie", s_checked);
    cJSON_AddNumberToObject(root, "progres", s_progress);
    xSemaphoreGive(s_lock);
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}

static void tick(void *arg)
{
    (void)arg;
    // Conversation en cours ou réseau absent : on repassera au tour suivant.
    if (esp_timer_get_time() >= s_next_check_us) {
        release_check();
    }
}

void release_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        ESP_LOGW(TAG, "recherche de mise à jour indisponible");
        return;
    }
    s_next_check_us = esp_timer_get_time() + FIRST_CHECK_S * 1000000LL;
    const esp_timer_create_args_t args = { .callback = tick, .name = "release" };
    esp_timer_handle_t timer;
    if (esp_timer_create(&args, &timer) != ESP_OK || esp_timer_start_periodic(timer, 30 * 1000000LL) != ESP_OK) {
        ESP_LOGW(TAG, "recherche de mise à jour indisponible");
    }
}
