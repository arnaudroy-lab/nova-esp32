#include "hermes.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hermes_proto.h"
#include "settings.h"

static const char *TAG = "hermes";

#define RESPONSE_MAX 65536
// Ce que la voix aura à résumer : au-delà, Gemini n'en ferait rien de plus.
#define ANSWER_MAX 3000

static settings_hermes_t s_config;
// La page web écrit les réglages pendant que la tâche peut les lire.
static SemaphoreHandle_t s_lock;
static TaskHandle_t s_task;
static volatile bool s_busy;
// Quelques octets de marge : la coupe doit voir le caractère entier pour ne pas le casser.
static char s_question[HERMES_QUESTION_MAX + 5];
static uint32_t s_ticket;
static hermes_done_t s_done;

static char *request_body(const char *question)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "model", "hermes-agent");
    cJSON_AddFalseToObject(root, "stream");
    cJSON *messages = cJSON_AddArrayToObject(root, "messages");
    cJSON *system = cJSON_CreateObject();
    cJSON_AddStringToObject(system, "role", "system");
    cJSON_AddStringToObject(system, "content",
                            "La demande vient de Nova, un assistant vocal. Réponds en français, en trois phrases "
                            "au plus, sans mise en forme ni liens.");
    cJSON_AddItemToArray(messages, system);
    cJSON *user = cJSON_CreateObject();
    cJSON_AddStringToObject(user, "role", "user");
    cJSON_AddStringToObject(user, "content", question);
    cJSON_AddItemToArray(messages, user);
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return body;
}

// Vrai avec la réponse dans out ; sinon out porte la cause à dire.
static bool ask_server(const settings_hermes_t *config, const char *question, char *out, size_t out_len)
{
    char url[HERMES_URL_MAX + 32];
    char auth[HERMES_KEY_MAX + 8];
    snprintf(url, sizeof(url), "%s/v1/chat/completions", config->url);
    snprintf(auth, sizeof(auth), "Bearer %s", config->key);
    char *body = request_body(question);
    char *response = heap_caps_malloc(RESPONSE_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const esp_http_client_config_t http = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .user_agent = "nova-dot",
        .timeout_ms = settings_prefs()->hermes_s * 1000,
        // Suivre une redirection enverrait la clé et le jeton à une autre adresse.
        .disable_auto_redirect = true,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t client = body != NULL && response != NULL ? esp_http_client_init(&http) : NULL;
    int status = 0;
    bool ok = false;
    if (client != NULL) {
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_header(client, "Authorization", auth);
        if (config->client_id[0] != '\0' && config->secret[0] != '\0') {
            esp_http_client_set_header(client, "CF-Access-Client-Id", config->client_id);
            esp_http_client_set_header(client, "CF-Access-Client-Secret", config->secret);
        }
        const int length = (int)strlen(body);
        if (esp_http_client_open(client, length) == ESP_OK && esp_http_client_write(client, body, length) == length &&
            esp_http_client_fetch_headers(client) >= 0) {
            status = esp_http_client_get_status_code(client);
            int total = 0;
            int n = 1;
            while (n > 0 && total < RESPONSE_MAX) {
                n = esp_http_client_read(client, response + total, RESPONSE_MAX - total);
                total += n > 0 ? n : 0;
            }
            ok = status == 200 && hermes_reply_text(response, total, out, out_len);
        }
        esp_http_client_cleanup(client);
    }
    if (!ok) {
        // Seul le code HTTP est journalisé : ni l'adresse, ni les secrets, ni la demande.
        ESP_LOGW(TAG, "demande refusée ou sans réponse, code %d", status);
        strlcpy(out, hermes_status_message(status), out_len);
    }
    memset(auth, 0, sizeof(auth));
    free(response);
    cJSON_free(body);
    return ok;
}

static void hermes_task(void *arg)
{
    (void)arg;
    static char answer[ANSWER_MAX + 1];
    static settings_hermes_t config;
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        config = s_config;
        xSemaphoreGive(s_lock);
        const bool ok = ask_server(&config, s_question, answer, sizeof(answer));
        memset(&config, 0, sizeof(config));
        const hermes_done_t done = s_done;
        const uint32_t ticket = s_ticket;
        // Libre avant la réponse : la voix peut enchaîner une autre demande.
        s_busy = false;
        done(ticket, ok, answer);
    }
}

void hermes_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    settings_load_hermes(&s_config);
    // La tâche n'écrit jamais en flash : sa pile peut rester en PSRAM, la RAM interne est rare.
    if (s_lock == NULL ||
        xTaskCreateWithCaps(hermes_task, "hermes", 10240, NULL, 3, &s_task, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) !=
            pdPASS) {
        ESP_LOGW(TAG, "assistant Hermes indisponible");
        s_task = NULL;
    }
}

bool hermes_configured(void)
{
    return s_task != NULL && s_config.url[0] != '\0' && s_config.key[0] != '\0';
}

void hermes_url(char *out, size_t out_len)
{
    out[0] = '\0';
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        strlcpy(out, s_config.url, out_len);
        xSemaphoreGive(s_lock);
    }
}

// Remplace la valeur si un texte valide est fourni ; faux s'il est refusé.
static bool take(const char *value, char *field, size_t field_len)
{
    if (value[0] == '\0') {
        return true;
    }
    if (!hermes_valid_secret(value, field_len - 1)) {
        return false;
    }
    strlcpy(field, value, field_len);
    return true;
}

esp_err_t hermes_save(const char *url, const char *key, const char *client_id, const char *secret)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    static settings_hermes_t next;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    next = s_config;
    xSemaphoreGive(s_lock);
    if (url[0] != '\0' && !hermes_normalize_url(url, next.url, sizeof(next.url))) {
        return ESP_ERR_INVALID_ARG;
    }
    // Nouvelle adresse : les anciens secrets ne doivent pas partir vers un autre serveur.
    if (strcmp(next.url, s_config.url) != 0 && s_config.url[0] != '\0' && key[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (strcmp(next.url, s_config.url) != 0) {
        next.key[0] = next.client_id[0] = next.secret[0] = '\0';
    }
    if (!take(key, next.key, sizeof(next.key)) || !take(client_id, next.client_id, sizeof(next.client_id)) ||
        !take(secret, next.secret, sizeof(next.secret))) {
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t err = settings_save_hermes(&next);
    if (err == ESP_OK) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_config = next;
        xSemaphoreGive(s_lock);
    }
    memset(&next, 0, sizeof(next));
    return err;
}

esp_err_t hermes_clear(void)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    static const settings_hermes_t empty;
    const esp_err_t err = settings_save_hermes(&empty);
    if (err == ESP_OK) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_config = empty;
        xSemaphoreGive(s_lock);
    }
    return err;
}

bool hermes_ask(const char *question, uint32_t ticket, hermes_done_t done)
{
    if (!hermes_configured() || s_busy || question[0] == '\0') {
        return false;
    }
    s_busy = true;
    strlcpy(s_question, question, sizeof(s_question));
    hermes_clip(s_question, HERMES_QUESTION_MAX);
    s_ticket = ticket;
    s_done = done;
    xTaskNotifyGive(s_task);
    return true;
}
