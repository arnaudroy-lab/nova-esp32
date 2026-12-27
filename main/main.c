#include "audio.h"
#include "board.h"
#include "board_config.h"
#include "clock.h"
#include "face.h"
#include "hermes.h"
#include "net.h"
#include "presence.h"
#include "release.h"
#include "reminder.h"
#include "settings.h"
#include "theme.h"
#include "update.h"
#include "voice.h"
#include "wake.h"

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "nova_dot";

static void boot_button_task(void *arg)
{
    (void)arg;
    gpio_config_t boot = {
        .pin_bit_mask = 1ULL << BOARD_BOOT_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&boot));

    bool was_down = false;
    bool setup_latched = false;
    int64_t down_since = 0;
    while (true) {
        const bool down = gpio_get_level(BOARD_BOOT_PIN) == 0;
        const int64_t now = esp_timer_get_time();
        if (down && !was_down) {
            down_since = now;
            setup_latched = false;
        }
        // Un appui long rouvre le réglage, sans effacer le réseau tout de suite.
        if (down && !setup_latched && (now - down_since) > 2500000) {
            setup_latched = true;
            net_open_setup();
        }
        if (!down && was_down && !setup_latched && !net_setup_active()) {
            face_state_t next = FACE_IDLE;
            switch (face_get_state()) {
            case FACE_IDLE:
                next = FACE_HAPPY;
                break;
            case FACE_HAPPY:
                next = FACE_SAD;
                break;
            case FACE_SAD:
                next = FACE_SURPRISED;
                break;
            case FACE_SURPRISED:
                next = FACE_ANGRY;
                break;
            case FACE_ANGRY:
                next = FACE_SLEEPY;
                break;
            case FACE_SLEEPY:
                next = FACE_CONFUSED;
                break;
            case FACE_CONFUSED:
                next = FACE_LISTENING;
                break;
            case FACE_LISTENING:
                next = FACE_THINKING;
                break;
            case FACE_THINKING:
                next = FACE_SPEAKING;
                break;
            case FACE_SPEAKING:
                next = FACE_ERROR;
                break;
            case FACE_ERROR:
                next = FACE_LOVE;
                break;
            // Les animations de gestes se voient ainsi sans reproduire chaque geste.
            case FACE_LOVE:
                next = FACE_DIZZY;
                break;
            case FACE_DIZZY:
                next = FACE_SULK;
                break;
            case FACE_SULK:
                next = FACE_UPSIDE;
                break;
            case FACE_UPSIDE:
                next = FACE_YAWN;
                break;
            case FACE_YAWN:
                next = FACE_WINK;
                break;
            default:
                next = FACE_IDLE;
                break;
            }
            if (lvgl_port_lock(100)) {
                face_note_activity();
                face_set_state(next);
                lvgl_port_unlock();
            }
        }
        was_down = down;
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

static void power_button_task(void *arg)
{
    (void)arg;
    gpio_config_t key = {
        .pin_bit_mask = 1ULL << BOARD_PWR_KEY_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&key));

    // Au démarrage sur batterie, PWR est encore enfoncé : on attend le relâchement.
    while (gpio_get_level(BOARD_PWR_KEY_PIN) == 0) {
        vTaskDelay(pdMS_TO_TICKS(30));
    }

    int64_t down_since = 0;
    while (true) {
        const bool down = gpio_get_level(BOARD_PWR_KEY_PIN) == 0;
        const int64_t now = esp_timer_get_time();
        if (down && down_since == 0) {
            down_since = now;
        }
        if (down && down_since != 0 && (now - down_since) > 3000000) {
            ESP_LOGI(TAG, "extinction");
            if (lvgl_port_lock(100)) {
                face_set_banner("Extinction", NULL);
                lvgl_port_unlock();
            }
            vTaskDelay(pdMS_TO_TICKS(400));
            board_power_off();
            down_since = 0;
        }
        if (!down) {
            down_since = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

// Ces chiffres disent ce qui peut encore tenir sur la carte avant d'ajouter une fonction.
#define STATS_PERIOD_S 10

static void stats_task(void *arg)
{
    (void)arg;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(STATS_PERIOD_S * 1000));
        ESP_LOGI(TAG, "écran %.1f images/s, SRAM libre %u, minimum %u, plus grand bloc %u",
                 (double)board_take_frames() / STATS_PERIOD_S,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(settings_init());
    // Lancée tôt : la surveillance doit tourner même si la suite du démarrage se bloque.
    update_start();
    theme_init();
    // Lit ses réglages ici : la tâche Gemini, en PSRAM, n'a pas le droit de lire la flash.
    hermes_init();
    ESP_ERROR_CHECK(board_init());

    if (!lvgl_port_lock(0)) {
        ESP_LOGE(TAG, "verrou LVGL indisponible");
        return;
    }
    face_create();
    lvgl_port_unlock();

    ESP_ERROR_CHECK(audio_init());
    audio_set_volume(settings_load_volume(AUDIO_VOLUME_DEFAULT));
    wake_set_enabled(settings_load_wake());
    // L'heure doit être prête avant la première question vocale.
    ESP_ERROR_CHECK(clock_start());
    // Le Wi-Fi démarre avant le détecteur de réveil, qui réserve beaucoup de RAM interne.
    ESP_ERROR_CHECK(reminder_init());
    ESP_ERROR_CHECK(net_start());
    net_wait_initial();
    // Les tâches voix démarrent avant le détecteur, qui réserve beaucoup de RAM interne.
    if (voice_start() != ESP_OK) {
        ESP_LOGE(TAG, "voix indisponible");
    }
    // L'appui long reste disponible si le modèle de réveil n'est pas encore en flash.
    if (wake_start() != ESP_OK) {
        ESP_LOGW(TAG, "réveil vocal indisponible");
    }
    ESP_ERROR_CHECK(presence_start());
    ESP_ERROR_CHECK(reminder_start());
    release_start();
    if (lvgl_port_lock(100)) {
        face_set_talk_handler(voice_set_talking);
        lvgl_port_unlock();
    }
    xTaskCreate(boot_button_task, "boot_btn", 4096, NULL, 3, NULL);
    xTaskCreate(power_button_task, "pwr_btn", 3072, NULL, 3, NULL);
    xTaskCreate(stats_task, "stats", 3072, NULL, 1, NULL);
    ESP_LOGI(TAG, "Nova, bureau");
}
