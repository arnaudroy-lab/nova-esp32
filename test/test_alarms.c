// cc -Imain test/test_alarms.c main/alarms.c -o /tmp/test_alarms && /tmp/test_alarms
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "alarms.h"

static int64_t at(int year, int month, int day, int hour, int minute)
{
    struct tm t = { .tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day,
                    .tm_hour = hour, .tm_min = minute, .tm_isdst = -1 };
    return (int64_t)mktime(&t);
}

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0/2,M10.5.0/3", 1);
    tzset();
    alarm_list_t list = { 0 };
    alarm_item_t item;
    const int64_t now = at(2026, 12, 23, 22, 0);

    // Minuteur : sonne une fois, à l'échéance.
    const int timer = alarms_add_timer(&list, 100, 60);
    assert(timer > 0);
    assert(!alarms_take_due(&list, 159, now, &item));
    assert(alarms_take_due(&list, 160, now, &item) && item.id == timer && item.kind == ALARM_TIMER);
    assert(!alarms_take_due(&list, 161, now, &item));
    assert(alarms_add_timer(&list, 0, 0) == 0 && alarms_add_timer(&list, 0, ALARMS_TIMER_MAX_S + 1) == 0);

    // Heure déjà passée aujourd'hui : demain.
    const int once = alarms_add_clock(&list, now, 7, 30, false);
    assert(once > 0 && list.items[0].due == at(2026, 12, 24, 7, 30));
    assert(alarms_remaining(&list.items[0], 0, now) == 9 * 3600 + 30 * 60);
    assert(alarms_take_due(&list, 0, at(2026, 12, 24, 7, 30), &item));
    assert(alarms_clear(&list) == 0);

    // Chaque jour : reportée, à la même heure locale malgré le changement d'heure.
    assert(alarms_add_clock(&list, at(2027, 3, 27, 6, 0), 7, 0, true) > 0);
    assert(alarms_take_due(&list, 0, at(2027, 3, 27, 7, 0), &item));
    assert(list.items[0].due == at(2027, 3, 28, 7, 0));
    // Carte restée éteinte : pas de sonnerie en retard, mais l'alarme reste.
    assert(!alarms_take_due(&list, 0, at(2027, 4, 2, 12, 0), &item));
    assert(list.items[0].due == at(2027, 4, 3, 7, 0));
    assert(alarms_remove(&list, list.items[0].id) && !alarms_remove(&list, 999));

    // Horloge pas à l'heure : refus, et rien ne sonne.
    assert(alarms_add_clock(&list, 1000, 7, 0, false) == 0);
    assert(alarms_add_clock(&list, now, 24, 0, false) == 0 && alarms_add_clock(&list, now, 7, 60, false) == 0);

    // Texte du rappel : conservé, et coupé entre deux caractères.
    const int noted = alarms_add_timer(&list, 0, 5);
    alarms_set_extra(&list, noted, "Sortir les poubelles", false);
    assert(alarms_take_due(&list, 5, now, &item) && strcmp(item.text, "Sortir les poubelles") == 0 && !item.bulletin);
    char longer[200] = "x";
    for (int i = 0; i < 60; i++) {
        strcat(longer, "é");
    }
    const int cut = alarms_add_clock(&list, now, 7, 0, false);
    alarms_set_extra(&list, cut, longer, true);
    assert(list.items[0].bulletin && strlen(list.items[0].text) == 79);
    assert((unsigned char)list.items[0].text[78] == 0xA9);
    alarms_clear(&list);

    // Liste pleine.
    for (int i = 0; i < ALARMS_MAX; i++) {
        assert(alarms_add_timer(&list, 0, 10) > 0);
    }
    assert(alarms_add_timer(&list, 0, 10) == 0);
    assert(alarms_clear(&list) == ALARMS_MAX);

    puts("alarmes : OK");
    return 0;
}
