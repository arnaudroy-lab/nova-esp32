#include "update.h"

#include <stdatomic.h>
#include <string.h>

#include "board.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"

static const char *TAG = "update";

#define CHUNK_SIZE 4096
// En-tête d'image puis en-tête de segment précèdent la description de l'application.
#define DESC_OFFSET (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))
#define HEADER_SIZE (DESC_OFFSET + sizeof(esp_app_desc_t))
// Durée de fonctionnement avant de faire confiance, et délai au-delà duquel on renonce.
#define TRUST_AFTER_S 30
#define GIVE_UP_AFTER_S 180

static void check_task(void *arg)
{
    (void)arg;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        const int64_t seconds = esp_timer_get_time() / 1000000;
        // La page est le critère : sans elle, seul le câble permettrait de corriger.
        if (seconds >= TRUST_AFTER_S && net_serving()) {
            esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(TAG, "nouvelle version validée");
            break;
        }
        if (seconds >= GIVE_UP_AFTER_S) {
            ESP_LOGE(TAG, "page inaccessible, retour à la version précédente");
            board_hold_power();
            esp_ota_mark_app_invalid_rollback_and_reboot();
            break;
        }
    }
    vTaskDelete(NULL);
}

void update_start(void)
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        // Pile en RAM interne : la validation écrit en flash.
        xTaskCreate(check_task, "update", 3072, NULL, 2, NULL);
    }
}

static void banner(const char *title, const char *detail)
{
    if (lvgl_port_lock(200)) {
        face_note_activity();
        face_set_banner(title, detail);
        lvgl_port_unlock();
    }
}

static int receive(void *ctx, char *out, size_t len)
{
    httpd_req_t *req = ctx;
    // Un Wi-Fi qui hésite ne doit pas annuler l'envoi au premier silence.
    for (int attempt = 0; attempt < 4; attempt++) {
        const int n = httpd_req_recv(req, out, len);
        if (n != HTTPD_SOCK_ERR_TIMEOUT) {
            return n;
        }
    }
    return HTTPD_SOCK_ERR_TIMEOUT;
}

static atomic_flag s_busy = ATOMIC_FLAG_INIT;

bool update_claim(void)
{
    return !atomic_flag_test_and_set(&s_busy);
}

void update_unclaim(void)
{
    atomic_flag_clear(&s_busy);
}

update_result_t update_apply(update_read_t read, void *ctx, int total, const char *version, volatile int *progress)
{
    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    if (target == NULL || total <= (int)HEADER_SIZE || total > (int)target->size) {
        return UPDATE_BAD_SIZE;
    }
    char *chunk = heap_caps_malloc(CHUNK_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (chunk == NULL) {
        return UPDATE_NO_MEMORY;
    }

    size_t filled = 0;
    while (filled < HEADER_SIZE) {
        const int n = read(ctx, chunk + filled, CHUNK_SIZE - filled);
        if (n <= 0) {
            free(chunk);
            return UPDATE_FAILED;
        }
        filled += n;
    }
    // Le bootloader ou les modèles vocaux, choisis par erreur, rendraient la carte inutilisable.
    esp_app_desc_t desc;
    memcpy(&desc, chunk + DESC_OFFSET, sizeof(desc));
    if ((uint8_t)chunk[0] != ESP_IMAGE_HEADER_MAGIC || desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(desc.project_name, esp_app_get_description()->project_name, sizeof(desc.project_name)) != 0) {
        free(chunk);
        return UPDATE_NOT_NOVA;
    }
    // Un fichier qui n'annonce pas la version de sa release serait reproposé sans fin.
    if (version != NULL && strncmp(desc.version, version, sizeof(desc.version)) != 0) {
        free(chunk);
        return UPDATE_WRONG_VERSION;
    }

    esp_ota_handle_t ota;
    esp_err_t err = esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    if (err != ESP_OK) {
        free(chunk);
        ESP_LOGE(TAG, "début impossible : %s", esp_err_to_name(err));
        return UPDATE_BUSY;
    }
    banner("Mise à jour", "Ne pas débrancher");

    int remaining = total - (int)filled;
    err = esp_ota_write(ota, chunk, filled);
    while (err == ESP_OK && remaining > 0) {
        const int n = read(ctx, chunk, remaining < CHUNK_SIZE ? remaining : CHUNK_SIZE);
        if (n <= 0) {
            err = ESP_FAIL;
            break;
        }
        err = esp_ota_write(ota, chunk, n);
        remaining -= n;
        if (progress != NULL) {
            *progress = (int)(100LL * (total - remaining) / total);
        }
    }
    free(chunk);

    // La fin vérifie la somme de contrôle : un fichier abîmé n'est jamais démarré.
    if (err == ESP_OK) {
        err = esp_ota_end(ota);
    } else {
        esp_ota_abort(ota);
    }
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(target);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mise à jour refusée : %s", esp_err_to_name(err));
        banner(NULL, NULL);
        return UPDATE_FAILED;
    }
    return UPDATE_OK;
}

// Le refus ferme la connexion : le reste du fichier n'est pas lu.
static esp_err_t refuse(httpd_req_t *req, const char *status, const char *reason)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_sendstr(req, reason);
    return ESP_FAIL;
}

esp_err_t update_receive(httpd_req_t *req)
{
    if (!update_claim()) {
        return refuse(req, "409 Conflict", "Une mise à jour est déjà en cours.");
    }
    const update_result_t result = update_apply(receive, req, (int)req->content_len, NULL, NULL);
    if (result != UPDATE_OK) {
        update_unclaim();
    }
    switch (result) {
    case UPDATE_OK:
        break;
    case UPDATE_BAD_SIZE:
        return refuse(req, "400 Bad Request", "Taille de fichier refusée.");
    case UPDATE_NO_MEMORY:
        return refuse(req, "500 Internal Server Error", "Mémoire insuffisante.");
    case UPDATE_NOT_NOVA:
        return refuse(req, "400 Bad Request", "Ce n'est pas le fichier nova_dot.bin de Nova.");
    case UPDATE_BUSY:
        return refuse(req, "409 Conflict", "Mise à jour impossible pour l'instant, réessaie dans une minute.");
    default:
        return refuse(req, "400 Bad Request", "Envoi interrompu ou fichier abîmé. Rien n'a changé.");
    }

    ESP_LOGI(TAG, "version reçue, redémarrage");
    httpd_resp_sendstr(req, "ok");
    banner("Mise à jour", "Redémarrage");
    // Le temps que la réponse parte.
    vTaskDelay(pdMS_TO_TICKS(1500));
    board_restart();
    return ESP_OK;
}
