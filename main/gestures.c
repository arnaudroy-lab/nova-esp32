#include "gestures.h"

#include <stdlib.h>

// Course minimale d'un aller : un doigt qui tremble ne doit pas compter.
#define STROKE_PX 50
#define STROKE_REVERSALS 2

// Au-delà de ce calme, la secousse suivante en est une nouvelle.
#define BOUT_GAP_US 600000
#define DIZZY_AFTER_US 1000000
#define DIZZY_MIN_JOLTS 5
#define SULK_WINDOW_US 30000000

// Accéléromètre réglé sur ±2 g : 16384 pour 1 g. Mesuré sur la carte : l'axe vertical est x,
// positif à l'endroit, négatif tête en bas.
#define UPSIDE_MIN 12000

void caress_reset(caress_t *caress, int x)
{
    caress->extreme = x;
    caress->direction = 0;
    caress->reversals = 0;
}

bool caress_feed(caress_t *caress, int x)
{
    const int delta = x - caress->extreme;
    if (caress->direction == 0) {
        if (abs(delta) >= STROKE_PX) {
            caress->direction = delta > 0 ? 1 : -1;
            caress->extreme = x;
        }
        return false;
    }
    if (delta * caress->direction > 0) {
        caress->extreme = x;
        return false;
    }
    if (abs(delta) < STROKE_PX) {
        return false;
    }
    caress->direction = -caress->direction;
    caress->extreme = x;
    caress->reversals++;
    return caress->reversals >= STROKE_REVERSALS;
}

shake_event_t shake_feed(shake_t *shake, int64_t now_us, bool jolt)
{
    if (!jolt) {
        return SHAKE_NONE;
    }
    const bool new_bout = shake->jolts == 0 || (now_us - shake->last_us) > BOUT_GAP_US;
    shake->last_us = now_us;
    if (new_bout) {
        shake->start_us = now_us;
        shake->jolts = 1;
        shake->reported = false;
        for (int i = 0; i < SHAKE_SULK_BOUTS - 1; i++) {
            shake->bouts[i] = shake->bouts[i + 1];
        }
        shake->bouts[SHAKE_SULK_BOUTS - 1] = now_us;
        if (shake->bouts[0] != 0 && (now_us - shake->bouts[0]) <= SULK_WINDOW_US) {
            for (int i = 0; i < SHAKE_SULK_BOUTS; i++) {
                shake->bouts[i] = 0;
            }
            shake->reported = true;
            return SHAKE_SULK;
        }
        return SHAKE_JOLT;
    }
    shake->jolts++;
    if (!shake->reported && (now_us - shake->start_us) >= DIZZY_AFTER_US && shake->jolts >= DIZZY_MIN_JOLTS) {
        shake->reported = true;
        return SHAKE_DIZZY;
    }
    return SHAKE_NONE;
}

bool gesture_upside_down(int x, int y, int z)
{
    const int down = -x;
    return down > UPSIDE_MIN && down > abs(y) && down > abs(z);
}
