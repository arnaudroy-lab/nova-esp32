#include "presence.h"

#include <math.h>
#include <stdlib.h>

#include "board.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gestures.h"
#include "imu.h"
#include "settings.h"
#include "sound.h"

static const char *TAG = "presence";

static face_state_t s_mood = FACE_IDLE;
static int64_t s_mood_until_us;
static bool s_asleep;
static volatile bool s_sleep_requested;

// Écart entre deux mesures, en unités brutes, à partir duquel c'est une secousse.
#define SHAKE_DELTA 11000
// Basculement qui suffit à réveiller, sans avoir à secouer.
#define WAKE_MOVE_RAD 0.12f
#define UPSIDE_HOLD_US 700000

static int16_t clamp_look(int value, int16_t limit)
{
    // Le regard suit l'écran, sans sortir du cercle ni trop monter ou descendre.
    if (value > limit) {
        return limit;
    }
    if (value < -limit) {
        return (int16_t)(-limit);
    }
    return (int16_t)value;
}

static float wrap_angle(float delta)
{
    // atan2 saute de +pi à -pi : sans ce repli, le regard partirait d'un coup.
    while (delta > 3.1415926f) {
        delta -= 6.2831852f;
    }
    while (delta < -3.1415926f) {
        delta += 6.2831852f;
    }
    return delta;
}

static void set_face(face_state_t state)
{
    if (lvgl_port_lock(100)) {
        face_set_state(state);
        lvgl_port_unlock();
    }
}

// Réaction à un geste : elle remplace l'humeur en cours et sort de la veille.
static void react(face_state_t state, int duration_ms)
{
    if (!lvgl_port_lock(100)) {
        return;
    }
    const bool done = face_react(state, duration_ms);
    lvgl_port_unlock();
    if (done) {
        s_mood_until_us = 0;
        s_asleep = false;
        board_set_backlight((uint8_t)settings_prefs()->bright);
    }
}

static void presence_task(void *arg)
{
    (void)arg;
    int16_t prev_x = 0;
    int16_t prev_y = 0;
    bool have_prev = false;
    int filt_x = 0;
    int filt_y = 0;
    int filt_z = 0;
    bool have_filter = false;
    float rest_pitch = 0;
    float rest_roll = 0;
    bool have_rest = false;
    int64_t still_since = 0;
    float prev_pitch = 0;
    float prev_roll = 0;
    shake_t shaking = { 0 };
    int64_t upside_since = 0;
    bool upside_shown = false;

    while (true) {
        int16_t x = 0;
        int16_t y = 0;
        int16_t z = 0;
        const bool imu_ok = imu_read_accel(&x, &y, &z);
        const int64_t now = esp_timer_get_time();

        // Sans le verrou, l'état est inconnu : le supposer au repos endormait la carte en pleine réponse.
        if (!lvgl_port_lock(50)) {
            vTaskDelay(pdMS_TO_TICKS(80));
            continue;
        }
        const face_state_t state = face_get_state();
        const int64_t last = face_last_activity_us();
        lvgl_port_unlock();

        const bool busy = state == FACE_LISTENING || state == FACE_THINKING || state == FACE_SPEAKING || state == FACE_ERROR;

        // Après une conversation, la dernière mesure est trop vieille pour être comparée.
        if (busy) {
            have_prev = false;
            upside_since = 0;
        }

        if (imu_ok && !busy) {
            if (!have_filter) {
                filt_x = x;
                filt_y = y;
                filt_z = z;
                have_filter = true;
            } else {
                // Un peu de lissage évite que le regard tremble au repos.
                filt_x += (x - filt_x) / 3;
                filt_y += (y - filt_y) / 3;
                filt_z += (z - filt_z) / 3;
            }

            // Les angles restent utilisables à plat comme carte tenue face à soi.
            const float pitch = atan2f(-(float)filt_x, (float)filt_z);
            const float roll = atan2f((float)filt_y, (float)filt_z);
            const float moved = fabsf(wrap_angle(pitch - prev_pitch)) + fabsf(wrap_angle(roll - prev_roll));
            prev_pitch = pitch;
            prev_roll = roll;
            if (s_asleep && have_rest && moved > WAKE_MOVE_RAD && lvgl_port_lock(50)) {
                face_note_activity();
                lvgl_port_unlock();
            }

            if (!have_rest) {
                rest_pitch = pitch;
                rest_roll = roll;
                have_rest = true;
                still_since = now;
            } else if (moved > 0.035f) {
                still_since = now;
            } else if ((now - still_since) > 1200000) {
                const float off_pitch = fabsf(wrap_angle(pitch - rest_pitch));
                const float off_roll = fabsf(wrap_angle(roll - rest_roll));
                // Une nouvelle pose tenue, par exemple la carte relevée, redevient le centre du regard.
                if (off_pitch > 0.45f || off_roll > 0.45f) {
                    rest_pitch = pitch;
                    rest_roll = roll;
                }
            }

            const float look_x_deg = wrap_angle(pitch - rest_pitch) * 57.2958f;
            const float look_y_deg = wrap_angle(roll - rest_roll) * 57.2958f;
            // Le vertical était trop ample : un petit basculement faisait monter ou baisser les yeux trop loin.
            const int16_t look_x = clamp_look((int)(look_x_deg * 2.2f), 18);
            const int16_t look_y = clamp_look((int)(look_y_deg * 1.0f), 9);
            if (lvgl_port_lock(50)) {
                face_set_look(look_x, look_y);
                lvgl_port_unlock();
            }

            if (have_prev) {
                const bool jolt = abs(x - prev_x) + abs(y - prev_y) > SHAKE_DELTA;
                switch (shake_feed(&shaking, now, jolt)) {
                case SHAKE_JOLT:
                    react(FACE_SURPRISED, 1200);
                    break;
                case SHAKE_DIZZY:
                    react(FACE_DIZZY, 3000);
                    break;
                case SHAKE_SULK:
                    react(FACE_SULK, 6000);
                    break;
                default:
                    break;
                }
            }
            // La tête en bas doit être tenue : un geste qui passe par là ne compte pas.
            if (gesture_upside_down(x, y, z)) {
                if (upside_since == 0) {
                    upside_since = now;
                } else if (now - upside_since > UPSIDE_HOLD_US && (state == FACE_IDLE || state == FACE_SLEEPY)) {
                    ESP_LOGI(TAG, "tête en bas, axes %d %d %d", x, y, z);
                    react(FACE_UPSIDE, 0);
                    upside_shown = true;
                }
            } else {
                upside_since = 0;
                if (upside_shown && state == FACE_UPSIDE) {
                    set_face(FACE_IDLE);
                }
                upside_shown = false;
            }
            prev_x = x;
            prev_y = y;
            have_prev = true;
        }

        if (!busy && s_mood_until_us != 0 && now >= s_mood_until_us) {
            s_mood = FACE_IDLE;
            s_mood_until_us = 0;
            if (state != FACE_SLEEPY) {
                set_face(FACE_IDLE);
            }
        }

        const bool asked = s_sleep_requested;
        s_sleep_requested = false;
        if (asked && !busy) {
            sound_play(FACE_SLEEPY);
        }
        if (!busy && (asked || (!s_asleep && (now - last) > settings_prefs()->sleep_s * 1000000LL && (state == FACE_IDLE || state == FACE_HAPPY)))) {
            s_mood_until_us = 0;
            s_asleep = true;
            set_face(FACE_SLEEPY);
            board_set_backlight((uint8_t)settings_prefs()->dim);
            ESP_LOGI(TAG, "veille");
        }

        // Une demande à l'instant ne doit pas être annulée par un toucher juste avant.
        if (s_asleep && !asked && (now - last) < 400000) {
            s_asleep = false;
            // Pendant une conversation le visage reste à l'écoute ; sinon il bâille en se réveillant.
            if (state == FACE_SLEEPY) {
                react(FACE_YAWN, 1400);
            }
            board_set_backlight((uint8_t)settings_prefs()->bright);
            ESP_LOGI(TAG, "réveil");
        }

        vTaskDelay(pdMS_TO_TICKS(80));
    }
}

void presence_show_mood(face_state_t state)
{
    s_mood = state;
    s_mood_until_us = esp_timer_get_time() + 4500000;
    s_asleep = false;
    board_set_backlight((uint8_t)settings_prefs()->bright);
    set_face(state);
}

void presence_apply_brightness(void)
{
    const prefs_t *prefs = settings_prefs();
    board_set_backlight((uint8_t)(s_asleep ? prefs->dim : prefs->bright));
}

void presence_sleep(void)
{
    s_sleep_requested = true;
}

esp_err_t presence_start(void)
{
    if (imu_init() != ESP_OK) {
        ESP_LOGW(TAG, "inclinaison ignorée");
    }
    xTaskCreate(presence_task, "presence", 4096, NULL, 3, NULL);
    return ESP_OK;
}
