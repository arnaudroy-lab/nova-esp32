#include "playback.h"

#include "audio.h"
#include "board_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sound.h"

static const char *TAG = "playback";

// Assez pour un bulletin, tout en laissant de la PSRAM au reste du firmware.
#define PLAY_SAMPLES (BOARD_AUDIO_SAMPLE_RATE * 45)
// Sans fin de réponse ni nouveau son, on rend la main : sinon le micro resterait coupé pour toujours.
#define STALL_US 15000000

static SemaphoreHandle_t s_lock;
static int16_t *s_buf;
static size_t s_head;
static size_t s_tail;
static size_t s_count;
static volatile bool s_playing;
static bool s_done;
static volatile uint32_t s_generation;
static int64_t s_last_push_us;
static void (*s_on_done)(void);
// Non nul pendant une attente annoncée.
static void (*s_on_quiet)(void);

static uint8_t speech_level(const int16_t *samples, int count)
{
    int peak = 0;
    for (int i = 0; i < count; i++) {
        const int value = samples[i] < 0 ? -samples[i] : samples[i];
        if (value > peak) {
            peak = value;
        }
    }
    const int level = peak / 280;
    return (uint8_t)(level > 100 ? 100 : level);
}

uint32_t playback_generation(void)
{
    return s_generation;
}

bool playback_active(void)
{
    return s_playing;
}

bool playback_push(uint32_t generation, const int16_t *samples, int count)
{
    int i = 0;
    while (i < count) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (generation != s_generation) {
            xSemaphoreGive(s_lock);
            return false;
        }
        s_playing = true;
        s_done = false;
        s_last_push_us = esp_timer_get_time();
        while (i < count && s_count < PLAY_SAMPLES) {
            s_buf[s_tail] = samples[i++];
            s_tail = (s_tail + 1) % PLAY_SAMPLES;
            s_count++;
        }
        xSemaphoreGive(s_lock);
        if (i < count) {
            // Le haut-parleur doit d'abord libérer de la place : on ne jette pas le début.
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    return true;
}

void playback_finish(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_playing) {
        s_done = true;
    }
    xSemaphoreGive(s_lock);
}

void playback_hold(void (*on_quiet)(void))
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_on_quiet = on_quiet;
    xSemaphoreGive(s_lock);
}

void playback_resume(void)
{
    playback_hold(NULL);
}

void playback_abort(void)
{
    // Appelé depuis la tâche d'affichage : on vide seulement, la tâche de lecture coupe le son.
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_generation++;
    s_head = 0;
    s_tail = 0;
    s_count = 0;
    s_playing = false;
    s_done = false;
    s_on_quiet = NULL;
    xSemaphoreGive(s_lock);
    face_set_speech_level(0);
}

static void playback_task(void *arg)
{
    (void)arg;
    int16_t samples[256];
    while (true) {
        int got = 0;
        bool finished = false;
        void (*quiet)(void) = NULL;

        xSemaphoreTake(s_lock, portMAX_DELAY);
        const bool playing = s_playing;
        if (playing) {
            while (got < 256 && s_count > 0) {
                samples[got++] = s_buf[s_head];
                s_head = (s_head + 1) % PLAY_SAMPLES;
                s_count--;
            }
            if (got == 0 && s_on_quiet != NULL) {
                // L'annonce est dite : on rend le haut-parleur, la suite arrivera plus tard.
                s_playing = false;
                s_done = false;
                quiet = s_on_quiet;
            } else if (got == 0 && (s_done || esp_timer_get_time() - s_last_push_us > STALL_US)) {
                s_playing = false;
                s_done = false;
                finished = true;
            }
        }
        xSemaphoreGive(s_lock);

        // Les petits sons passent par cette tâche, seule maîtresse du haut-parleur ; la réponse prime.
        if (playing) {
            sound_stop();
        } else if (!finished) {
            const int tone = sound_next(samples, 256);
            if (tone > 0) {
                audio_set_output(true);
                audio_write(samples, tone);
                continue;
            }
        }

        if (got > 0) {
            audio_set_output(true);
            face_set_speech_level(speech_level(samples, got));
            audio_write(samples, got);
            continue;
        }
        if (quiet != NULL) {
            audio_set_output(false);
            face_set_speech_level(0);
            quiet();
        } else if (finished) {
            audio_set_output(false);
            face_set_speech_level(0);
            s_on_done();
        } else if (!playing) {
            audio_set_output(false);
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

esp_err_t playback_start(void (*on_done)(void))
{
    s_on_done = on_done;
    s_lock = xSemaphoreCreateMutex();
    s_buf = heap_caps_malloc(PLAY_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_lock == NULL || s_buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    // La lecture ne touche pas à la NVS : sa pile peut vivre en PSRAM.
    if (xTaskCreateWithCaps(playback_task, "voice_play", 4096, NULL, 6, NULL, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGE(TAG, "tâche de lecture impossible");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
