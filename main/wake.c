#include "wake.h"

#include <stdlib.h>
#include <string.h>

#include "esp_afe_config.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "esp_wn_models.h"
#include "model_path.h"
#include "settings.h"

static const char *TAG = "wake";

static const esp_afe_sr_iface_t *s_afe;
static esp_afe_sr_data_t *s_afe_data;
static int16_t *s_feed;
static int s_feed_chunk;
static int s_feed_fill;
static bool s_ready;
static volatile bool s_detected;
static volatile bool s_enabled = true;
static int64_t s_last_detect_us;

// Le micro fournit 24 kHz. On interpole vers 16 kHz pour WakeNet.
static int16_t s_prev;
static bool s_have_prev;
static uint32_t s_phase;

// Compromis trouvé sur la carte : « Hey Nova » était souvent manqué au seuil du modèle (environ
// 0,62) et presque jamais reconnu à 0,56. À 0,50, des réveils involontaires survenaient dans le
// bruit, et chacun envoie du son à Google.
// Toutes les 5 s, pour savoir si la voix arrive assez fort au détecteur.
#define LEVEL_LOG_SAMPLES (16000 * 5)

// Niveau sans la composante continue, que le micro fait dériver même en silence.
static void log_level(const int16_t *samples, int count)
{
    static int64_t total;
    static int fed;
    static int loudest;

    int32_t sum = 0;
    for (int i = 0; i < count; i++) {
        sum += samples[i];
    }
    const int32_t mean = sum / count;
    int32_t deviation = 0;
    for (int i = 0; i < count; i++) {
        deviation += samples[i] > mean ? samples[i] - mean : mean - samples[i];
    }
    const int level = (int)(deviation / count);
    loudest = level > loudest ? level : loudest;
    total += deviation;
    fed += count;
    if (fed >= LEVEL_LOG_SAMPLES) {
        ESP_LOGI(TAG, "niveau du micro : moyen %d, maximum %d", (int)(total / fed), loudest);
        total = 0;
        fed = 0;
        loudest = 0;
    }
}

// La sensibilité peut être changée depuis la page pendant que le détecteur tourne.
static void apply_sensitivity(void)
{
    static int applied = -1;
    const int level = settings_prefs()->wake_level;
    if (level == applied) {
        return;
    }
    applied = level;
    const float threshold = prefs_wake_threshold(level);
    if (s_afe->set_wakenet_threshold(s_afe_data, 1, threshold) != 1) {
        ESP_LOGW(TAG, "seuil de réveil refusé");
    } else {
        ESP_LOGI(TAG, "seuil de réveil %.2f", (double)threshold);
    }
}

static void push_16k(int16_t sample)
{
    if (s_feed == NULL || s_feed_chunk <= 0) {
        return;
    }
    s_feed[s_feed_fill++] = sample;
    if (s_feed_fill >= s_feed_chunk) {
        log_level(s_feed, s_feed_fill);
        apply_sensitivity();
        s_afe->feed(s_afe_data, s_feed);
        s_feed_fill = 0;
    }
}

static void fetch_task(void *arg)
{
    (void)arg;
    while (true) {
        afe_fetch_result_t *result = s_afe->fetch_with_delay(s_afe_data, pdMS_TO_TICKS(200));
        if (result == NULL || result->ret_value == ESP_FAIL) {
            continue;
        }
        if (result->wakeup_state == WAKENET_DETECTED) {
            const int64_t now = esp_timer_get_time();
            // Un même « Hey Nova » ne doit pas relancer l'écoute plusieurs fois.
            if ((now - s_last_detect_us) > 1500000) {
                s_last_detect_us = now;
                s_detected = true;
                ESP_LOGI(TAG, "Hey Nova");
            }
        }
    }
}

esp_err_t wake_start(void)
{
    srmodel_list_t *models = esp_srmodel_init("model");
    if (models == NULL) {
        ESP_LOGW(TAG, "modèles de réveil absents");
        return ESP_ERR_NOT_FOUND;
    }

    afe_config_t *config = afe_config_init("M", models, AFE_TYPE_FD, AFE_MODE_LOW_COST);
    if (config == NULL) {
        ESP_LOGW(TAG, "configuration du détecteur impossible");
        return ESP_FAIL;
    }
    // Pas de haut-parleur pendant l'écoute : l'annulation d'écho est inutile ici.
    config->aec_init = false;
    config->se_init = false;
    config->ns_init = false;
    config->agc_init = false;
    config->vad_init = true;
    config->wakenet_init = true;
    config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    config->wakenet_model_name = esp_srmodel_filter(models, ESP_WN_PREFIX, "heynova");
    if (config->wakenet_model_name == NULL) {
        ESP_LOGW(TAG, "modèle Hey Nova introuvable");
        afe_config_free(config);
        return ESP_ERR_NOT_FOUND;
    }

    s_afe = esp_afe_handle_from_config(config);
    s_afe_data = s_afe ? s_afe->create_from_config(config) : NULL;
    afe_config_free(config);
    if (s_afe == NULL || s_afe_data == NULL) {
        ESP_LOGW(TAG, "détecteur indisponible");
        return ESP_FAIL;
    }

    apply_sensitivity();

    s_feed_chunk = s_afe->get_feed_chunksize(s_afe_data);
    const int channels = s_afe->get_feed_channel_num(s_afe_data);
    if (s_feed_chunk <= 0 || channels != 1) {
        ESP_LOGW(TAG, "format micro inattendu");
        return ESP_FAIL;
    }
    s_feed = heap_caps_malloc((size_t)s_feed_chunk * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_feed == NULL) {
        return ESP_ERR_NO_MEM;
    }

    // La détection ne lit pas la flash : sa pile peut rester en PSRAM.
    if (xTaskCreatePinnedToCoreWithCaps(fetch_task, "wake_fetch", 8192, NULL, 5, NULL, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGW(TAG, "tâche de détection impossible");
        return ESP_ERR_NO_MEM;
    }
    s_ready = true;
    ESP_LOGI(TAG, "écoute Hey Nova, trame %d", s_feed_chunk);
    return ESP_OK;
}

bool wake_ready(void)
{
    return s_ready;
}

void wake_feed(const int16_t *samples, int count)
{
    if (!s_ready || samples == NULL || count <= 0) {
        return;
    }
    for (int i = 0; i < count; i++) {
        const int16_t current = samples[i];
        if (!s_have_prev) {
            s_prev = current;
            s_have_prev = true;
            continue;
        }
        // 24 kHz vers 16 kHz : deux sorties pour trois entrées.
        s_phase += 2;
        while (s_phase >= 3) {
            s_phase -= 3;
            const int32_t mixed = ((int32_t)s_prev * (int32_t)(3 - s_phase) + (int32_t)current * (int32_t)s_phase) / 3;
            push_16k((int16_t)mixed);
        }
        s_prev = current;
    }
}

void wake_set_enabled(bool enabled)
{
    s_enabled = enabled;
    s_detected = false;
}

bool wake_enabled(void)
{
    return s_enabled;
}

bool wake_take(void)
{
    if (!s_detected) {
        return false;
    }
    s_detected = false;
    return true;
}
