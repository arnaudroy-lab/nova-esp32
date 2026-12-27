#include "reminder.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "audio.h"
#include "board.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "settings.h"
#include "sound.h"
#include "voice.h"

static const char *TAG = "reminder";

#define RING_PERIOD_US 2000000
// La sonnerie doit s'entendre même si Nova est réglée très bas.
#define RING_MIN_VOLUME 60
// Le carillon se termine avant que Nova dise le rappel.
#define SPEAK_AFTER_US 1500000
#define CITY_MAX 48

static alarm_list_t s_list;
static SemaphoreHandle_t s_lock;
static bool s_dirty;
static volatile bool s_ringing;
static volatile bool s_stop_requested;
static char s_city[CITY_MAX];

static int64_t mono_seconds(void)
{
    return esp_timer_get_time() / 1000000;
}

static void lock(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(s_lock);
}

int reminder_add_timer(int seconds, const char *text)
{
    lock();
    const int id = alarms_add_timer(&s_list, mono_seconds(), seconds);
    alarms_set_extra(&s_list, id, text, false);
    unlock();
    return id;
}

int reminder_add_alarm(int hour, int minute, bool daily, const char *text, bool bulletin)
{
    lock();
    const int id = alarms_add_clock(&s_list, time(NULL), hour, minute, daily);
    alarms_set_extra(&s_list, id, text, bulletin);
    s_dirty |= id != 0;
    unlock();
    return id;
}

bool reminder_set_city(const char *city)
{
    if (settings_save_city(city) != ESP_OK) {
        return false;
    }
    lock();
    strlcpy(s_city, city, sizeof(s_city));
    unlock();
    return true;
}

bool reminder_remove(int id)
{
    lock();
    const bool removed = alarms_remove(&s_list, id);
    s_dirty |= removed;
    unlock();
    return removed;
}

int reminder_clear(void)
{
    lock();
    const int removed = alarms_clear(&s_list);
    s_dirty |= removed > 0;
    unlock();
    return removed;
}

char *reminder_json(void)
{
    const int64_t mono = mono_seconds();
    const int64_t wall = time(NULL);
    // cJSON échappe les textes : ils viennent de la voix ou d'un formulaire.
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "sonne", s_ringing);
    lock();
    cJSON_AddStringToObject(root, "ville", s_city);
    cJSON *list = cJSON_AddArrayToObject(root, "liste");
    for (int i = 0; i < ALARMS_MAX; i++) {
        const alarm_item_t *item = &s_list.items[i];
        if (item->id == 0) {
            continue;
        }
        cJSON *entry = cJSON_CreateObject();
        cJSON_AddItemToArray(list, entry);
        cJSON_AddNumberToObject(entry, "id", item->id);
        cJSON_AddNumberToObject(entry, "reste_s", (double)alarms_remaining(item, mono, wall));
        cJSON_AddStringToObject(entry, "type", item->kind == ALARM_TIMER ? "minuteur" : "alarme");
        cJSON_AddStringToObject(entry, "texte", item->text);
        if (item->kind == ALARM_CLOCK) {
            char hour[8];
            snprintf(hour, sizeof(hour), "%02d:%02d", item->hour % 24, item->minute % 60);
            cJSON_AddStringToObject(entry, "heure", hour);
            cJSON_AddBoolToObject(entry, "chaque_jour", item->daily);
            cJSON_AddBoolToObject(entry, "bulletin", item->bulletin);
        }
    }
    unlock();
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}

bool reminder_ringing(void)
{
    return s_ringing;
}

void reminder_stop(void)
{
    if (s_ringing) {
        s_stop_requested = true;
    }
}

// Seules les alarmes sont enregistrées : un minuteur n'a plus de sens après un redémarrage.
static void save_if_changed(void)
{
    static alarm_list_t copy;
    lock();
    const bool dirty = s_dirty;
    s_dirty = false;
    copy = s_list;
    unlock();
    if (!dirty) {
        return;
    }
    for (int i = 0; i < ALARMS_MAX; i++) {
        if (copy.items[i].kind == ALARM_TIMER) {
            memset(&copy.items[i], 0, sizeof(copy.items[i]));
        }
    }
    if (settings_save_alarms(&copy, sizeof(copy)) != ESP_OK) {
        ESP_LOGW(TAG, "alarmes non enregistrées");
    }
}

static void end_ringing(void)
{
    s_ringing = false;
    s_stop_requested = false;
    sound_stop();
    audio_set_floor(0);
    if (lvgl_port_lock(200)) {
        face_set_note(NULL, NULL);
        if (face_get_state() == FACE_SURPRISED) {
            face_set_state(FACE_IDLE);
        }
        lvgl_port_unlock();
    }
}

// Demande à Nova de dire le rappel. Faux si elle ne peut pas parler maintenant.
static bool speak_note(const char *text)
{
    char prompt[ALARMS_TEXT_MAX + 160];
    snprintf(prompt, sizeof(prompt),
             "C'est l'heure d'un rappel que j'ai programmé. Dis-le-moi à voix haute en une phrase courte, "
             "sans appeler d'outil. Le rappel : %s", text);
    return voice_can_talk() && voice_ask_text(prompt);
}

static void speak_bulletin(void)
{
    char city[CITY_MAX];
    lock();
    strlcpy(city, s_city, sizeof(city));
    unlock();
    char prompt[300];
    if (city[0] != '\0') {
        snprintf(prompt, sizeof(prompt),
                 "C'est le réveil. Dis bonjour, donne la date, la météo du jour à %s, puis les principales "
                 "actualités, en quelques phrases.", city);
    } else {
        strlcpy(prompt,
                "C'est le réveil. Dis bonjour, donne la date, puis les principales actualités en quelques phrases. "
                "Ajoute que la ville pour la météo se règle sur ta page web.", sizeof(prompt));
    }
    if (voice_can_talk()) {
        voice_ask_text(prompt);
    }
}

static void reminder_task(void *arg)
{
    (void)arg;
    static alarm_item_t due;
    bool pending = false;
    bool spoken = false;
    int64_t ring_started_us = 0;
    int64_t last_burst_us = 0;
    char title[32] = "";
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(100));
        lock();
        if (!pending && !s_ringing && alarms_take_due(&s_list, mono_seconds(), time(NULL), &due)) {
            pending = true;
            // Une alarme ponctuelle vient de quitter la liste.
            s_dirty |= due.kind == ALARM_CLOCK;
        }
        unlock();
        save_if_changed();

        if (!pending && !s_ringing) {
            continue;
        }
        if (s_stop_requested) {
            pending = false;
            end_ringing();
            if (spoken) {
                voice_interrupt();
            } else if (due.bulletin) {
                // Arrêté à la main : quelqu'un est levé pour écouter.
                speak_bulletin();
            }
            continue;
        }

        if (!lvgl_port_lock(100)) {
            continue;
        }
        const face_state_t state = face_get_state();
        lvgl_port_unlock();
        // Pas de sonnerie par-dessus une conversation ; parler pendant qu'elle sonne l'arrête.
        // La réflexion et la parole de Nova qui dit le rappel ne comptent pas.
        const bool nova_busy = state == FACE_THINKING || state == FACE_SPEAKING;
        if (state == FACE_LISTENING || (nova_busy && !spoken)) {
            if (s_ringing) {
                end_ringing();
            }
            continue;
        }

        const int64_t now = esp_timer_get_time();
        if (pending) {
            pending = false;
            spoken = false;
            s_ringing = true;
            ring_started_us = now;
            last_burst_us = 0;
            if (due.text[0] != '\0') {
                strlcpy(title, "Rappel", sizeof(title));
            } else if (due.kind == ALARM_TIMER) {
                strlcpy(title, "Minuteur terminé", sizeof(title));
            } else {
                snprintf(title, sizeof(title), "Alarme %02d:%02d", due.hour % 24, due.minute % 60);
            }
            audio_set_floor(RING_MIN_VOLUME);
            if (lvgl_port_lock(200)) {
                face_note_activity();
                face_set_note(title, due.text[0] != '\0' ? due.text : "Touche pour arrêter");
                lvgl_port_unlock();
            }
            ESP_LOGI(TAG, "sonnerie");
        }
        // Une sonnerie que personne n'entend ne doit pas durer indéfiniment.
        if (now - ring_started_us > settings_prefs()->ring_s * 1000000LL) {
            end_ringing();
            continue;
        }
        if (spoken) {
            continue;
        }
        if (due.text[0] != '\0' && last_burst_us != 0 && now - ring_started_us > SPEAK_AFTER_US && speak_note(due.text)) {
            spoken = true;
            continue;
        }
        // Sans voix (pas de réseau), le rappel continue de sonner comme une alarme.
        if (now - last_burst_us >= RING_PERIOD_US) {
            last_burst_us = now;
            if (lvgl_port_lock(200)) {
                face_set_state(FACE_SURPRISED);
                face_note_activity();
                lvgl_port_unlock();
            }
            board_set_backlight((uint8_t)settings_prefs()->bright);
            sound_play_ring();
        }
    }
}

esp_err_t reminder_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    alarm_list_t saved;
    if (settings_load_alarms(&saved, sizeof(saved)) == ESP_OK) {
        s_list = saved;
    }
    if (settings_load_city(s_city, sizeof(s_city)) != ESP_OK) {
        s_city[0] = '\0';
    }
    return ESP_OK;
}

esp_err_t reminder_start(void)
{
    // La pile reste en RAM interne : cette tâche écrit en NVS.
    return xTaskCreate(reminder_task, "reminder", 6144, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
