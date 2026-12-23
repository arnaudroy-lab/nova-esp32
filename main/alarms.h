#pragma once

#include <stdbool.h>
#include <stdint.h>

// Liste des minuteurs et des alarmes, sans dépendance à la carte pour pouvoir la tester.

#define ALARMS_MAX 8
#define ALARMS_TIMER_MAX_S 86400
// Au-delà de ce retard (carte éteinte, saut de l'horloge), on ne sonne plus.
#define ALARMS_LATE_S 300
// Octets, fin de chaîne comprise.
#define ALARMS_TEXT_MAX 81

typedef enum {
    ALARM_TIMER = 0,
    ALARM_CLOCK = 1,
} alarm_kind_t;

typedef struct {
    int64_t due;    // minuteur : secondes depuis le démarrage ; alarme : heure Unix
    uint16_t id;    // 0 : case libre
    uint8_t kind;
    uint8_t hour;
    uint8_t minute;
    uint8_t daily;
    uint8_t bulletin;                // Nova donne le bulletin une fois le réveil arrêté
    char text[ALARMS_TEXT_MAX];      // rappel à dire à voix haute ; vide : simple sonnerie
} alarm_item_t;

typedef struct {
    alarm_item_t items[ALARMS_MAX];
    uint16_t next_id;
} alarm_list_t;

// Un minuteur suit le temps écoulé, pour ne pas sauter quand l'horloge se recale.
// Rendent le numéro créé, ou 0 si la demande est refusée.
int alarms_add_timer(alarm_list_t *list, int64_t mono_s, int seconds);
int alarms_add_clock(alarm_list_t *list, int64_t wall_s, int hour, int minute, bool daily);
// Ajoute le texte et le bulletin à un élément tout juste créé.
void alarms_set_extra(alarm_list_t *list, int id, const char *text, bool bulletin);
bool alarms_remove(alarm_list_t *list, int id);
int alarms_clear(alarm_list_t *list);
int64_t alarms_remaining(const alarm_item_t *item, int64_t mono_s, int64_t wall_s);
// Rend une échéance atteinte : retirée de la liste, ou reportée au lendemain si elle se répète.
bool alarms_take_due(alarm_list_t *list, int64_t mono_s, int64_t wall_s, alarm_item_t *out);
// Faux tant que l'horloge n'est pas à l'heure : les alarmes attendent.
bool alarms_wall_valid(int64_t wall_s);
