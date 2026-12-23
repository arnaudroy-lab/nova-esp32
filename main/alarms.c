#include "alarms.h"

#include <string.h>
#include <time.h>

bool alarms_wall_valid(int64_t wall_s)
{
    // Novembre 2023 : avant, l'horloge n'a pas encore été réglée.
    return wall_s > 1700000000;
}

static alarm_item_t *free_slot(alarm_list_t *list)
{
    for (int i = 0; i < ALARMS_MAX; i++) {
        if (list->items[i].id == 0) {
            return &list->items[i];
        }
    }
    return NULL;
}

static uint16_t new_id(alarm_list_t *list)
{
    // Numéros courts et jamais réutilisés tout de suite : on les dit à voix haute.
    list->next_id = list->next_id >= 999 ? 1 : list->next_id + 1;
    return list->next_id;
}

// Prochaine occurrence après « after », à la même heure locale, changement d'heure compris.
static int64_t next_occurrence(int64_t after, int hour, int minute)
{
    const time_t base = (time_t)after;
    struct tm local;
    localtime_r(&base, &local);
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    time_t when = mktime(&local);
    if ((int64_t)when <= after) {
        local.tm_mday += 1;
        local.tm_hour = hour;
        local.tm_min = minute;
        local.tm_isdst = -1;
        when = mktime(&local);
    }
    return (int64_t)when;
}

int alarms_add_timer(alarm_list_t *list, int64_t mono_s, int seconds)
{
    alarm_item_t *item = free_slot(list);
    if (item == NULL || seconds < 1 || seconds > ALARMS_TIMER_MAX_S) {
        return 0;
    }
    *item = (alarm_item_t){ .due = mono_s + seconds, .id = new_id(list), .kind = ALARM_TIMER };
    return item->id;
}

int alarms_add_clock(alarm_list_t *list, int64_t wall_s, int hour, int minute, bool daily)
{
    alarm_item_t *item = free_slot(list);
    if (item == NULL || !alarms_wall_valid(wall_s) || hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return 0;
    }
    *item = (alarm_item_t){ .due = next_occurrence(wall_s, hour, minute), .id = new_id(list), .kind = ALARM_CLOCK,
                            .hour = (uint8_t)hour, .minute = (uint8_t)minute, .daily = daily };
    return item->id;
}

void alarms_set_extra(alarm_list_t *list, int id, const char *text, bool bulletin)
{
    for (int i = 0; i < ALARMS_MAX; i++) {
        alarm_item_t *item = &list->items[i];
        if (id <= 0 || item->id != id) {
            continue;
        }
        item->bulletin = bulletin;
        size_t n = text != NULL ? strlen(text) : 0;
        if (n >= ALARMS_TEXT_MAX) {
            n = ALARMS_TEXT_MAX - 1;
            // Couper au milieu d'un caractère accentué donnerait un texte illisible.
            while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) {
                n--;
            }
        }
        memcpy(item->text, text != NULL ? text : "", n);
        item->text[n] = '\0';
        return;
    }
}

bool alarms_remove(alarm_list_t *list, int id)
{
    for (int i = 0; i < ALARMS_MAX; i++) {
        if (id > 0 && list->items[i].id == id) {
            memset(&list->items[i], 0, sizeof(list->items[i]));
            return true;
        }
    }
    return false;
}

int alarms_clear(alarm_list_t *list)
{
    int removed = 0;
    for (int i = 0; i < ALARMS_MAX; i++) {
        removed += list->items[i].id != 0;
    }
    memset(list->items, 0, sizeof(list->items));
    return removed;
}

int64_t alarms_remaining(const alarm_item_t *item, int64_t mono_s, int64_t wall_s)
{
    const int64_t left = item->due - (item->kind == ALARM_TIMER ? mono_s : wall_s);
    return left > 0 ? left : 0;
}

bool alarms_take_due(alarm_list_t *list, int64_t mono_s, int64_t wall_s, alarm_item_t *out)
{
    for (int i = 0; i < ALARMS_MAX; i++) {
        alarm_item_t *item = &list->items[i];
        if (item->id == 0 || (item->kind == ALARM_CLOCK && !alarms_wall_valid(wall_s))) {
            continue;
        }
        const int64_t late = (item->kind == ALARM_TIMER ? mono_s : wall_s) - item->due;
        if (late < 0) {
            continue;
        }
        *out = *item;
        if (item->kind == ALARM_CLOCK && item->daily) {
            item->due = next_occurrence(wall_s, item->hour, item->minute);
        } else {
            memset(item, 0, sizeof(*item));
        }
        if (late <= ALARMS_LATE_S) {
            return true;
        }
    }
    return false;
}
