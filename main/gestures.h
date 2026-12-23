#pragma once

// Détection des gestes, sans dépendance à la carte : elle se teste sur le Mac.

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int extreme;
    int direction;
    int reversals;
} caress_t;

void caress_reset(caress_t *caress, int x);
// Vrai à chaque demi-tour, une fois la caresse reconnue.
bool caress_feed(caress_t *caress, int x);

typedef enum {
    SHAKE_NONE = 0,
    SHAKE_JOLT,
    SHAKE_DIZZY,
    SHAKE_SULK,
} shake_event_t;

#define SHAKE_SULK_BOUTS 3

typedef struct {
    int64_t start_us;
    int64_t last_us;
    int64_t bouts[SHAKE_SULK_BOUTS];
    int jolts;
    bool reported;
} shake_t;

shake_event_t shake_feed(shake_t *shake, int64_t now_us, bool jolt);

// Carte tenue verticalement, mais tête en bas.
bool gesture_upside_down(int x, int y, int z);
