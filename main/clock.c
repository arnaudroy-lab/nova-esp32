#include "clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_netif_sntp.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "rtc.h"

static const char *TAG = "clock";

static bool s_sntp_started;
static bool s_net_synced;
static bool s_low_banner;

static void apply_system_time(const struct tm *local)
{
    struct tm copy = *local;
    const time_t epoch = mktime(&copy);
    if (epoch < 0) {
        return;
    }
    const struct timeval tv = {
        .tv_sec = epoch,
        .tv_usec = 0,
    };
    settimeofday(&tv, NULL);
}

static void store_rtc_from_system(void)
{
    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    if (pcf85063_write(&local) != ESP_OK) {
        ESP_LOGW(TAG, "heure non écrite dans l'horloge");
    }
}

static void show_clock(void)
{
    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    if (local.tm_year < 124) {
        return;
    }

    char text[8];
    snprintf(text, sizeof(text), "%02d:%02d", local.tm_hour, local.tm_min);
    if (lvgl_port_lock(100)) {
        face_set_clock(text);
        lvgl_port_unlock();
    }
}

static void watch_battery(void)
{
    const float volts = board_battery_volts();
    // Sous 2,2 V, aucune batterie n'est branchée : la carte est seulement en USB.
    const bool low = volts >= 2.2f && volts < 3.50f;
    const bool recovered = volts >= 3.60f || volts < 2.2f;

    face_state_t state = FACE_IDLE;
    if (lvgl_port_lock(50)) {
        state = face_get_state();
        lvgl_port_unlock();
    }
    const bool quiet = !net_setup_active() && (state == FACE_IDLE || state == FACE_SLEEPY);

    if (low && quiet && !s_low_banner) {
        if (lvgl_port_lock(100)) {
            face_set_banner("Batterie faible", "Branche le câble");
            lvgl_port_unlock();
        }
        s_low_banner = true;
    } else if (s_low_banner && (recovered || !quiet)) {
        if (quiet && lvgl_port_lock(100)) {
            face_set_banner(NULL, NULL);
            lvgl_port_unlock();
        }
        s_low_banner = false;
    }
}

static void clock_task(void *arg)
{
    (void)arg;
    while (true) {
        if (net_is_online() && !s_net_synced) {
            if (!s_sntp_started) {
                esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                if (esp_netif_sntp_init(&config) == ESP_OK) {
                    s_sntp_started = true;
                }
            }
            if (s_sntp_started && esp_netif_sntp_sync_wait(0) == ESP_OK) {
                store_rtc_from_system();
                s_net_synced = true;
                ESP_LOGI(TAG, "heure synchronisée");
            }
        }

        show_clock();
        watch_battery();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

bool clock_format_now(char *out, size_t out_len)
{
    static const char *days[] = {
        "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi",
    };
    static const char *months[] = {
        "janvier", "février", "mars", "avril", "mai", "juin",
        "juillet", "août", "septembre", "octobre", "novembre", "décembre",
    };

    if (out == NULL || out_len == 0) {
        return false;
    }

    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    // Avant la synchro réseau, l'horloge peut encore être à l'époque Unix.
    if (local.tm_year < 124 || local.tm_wday < 0 || local.tm_wday > 6 || local.tm_mon < 0 || local.tm_mon > 11) {
        snprintf(out, out_len, "heure inconnue");
        return false;
    }

    snprintf(out, out_len, "%s %d %s %d, %d h %02d",
             days[local.tm_wday], local.tm_mday, months[local.tm_mon], local.tm_year + 1900,
             local.tm_hour, local.tm_min);
    return true;
}

esp_err_t clock_start(void)
{
    // Paris : l'heure affichée doit suivre le changement d'heure, pas rester en UTC.
    setenv("TZ", "CET-1CEST,M3.5.0/2,M10.5.0/3", 1);
    tzset();

    if (pcf85063_init() == ESP_OK) {
        struct tm local;
        if (pcf85063_read(&local)) {
            apply_system_time(&local);
            ESP_LOGI(TAG, "heure reprise de l'horloge");
        }
    }

    xTaskCreate(clock_task, "clock", 4096, NULL, 3, NULL);
    return ESP_OK;
}
