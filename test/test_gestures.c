// Lancer : cc -Imain test/test_gestures.c main/gestures.c -o /tmp/t && /tmp/t
#include <assert.h>
#include <stdio.h>

#include "gestures.h"

static int strokes(const int *xs, int n)
{
    caress_t c;
    caress_reset(&c, xs[0]);
    int hits = 0;
    for (int i = 1; i < n; i++) {
        hits += caress_feed(&c, xs[i]);
    }
    return hits;
}

static shake_event_t shake_for(shake_t *s, int64_t *now, int ms)
{
    shake_event_t strongest = SHAKE_NONE;
    for (int t = 0; t < ms; t += 80, *now += 80000) {
        const shake_event_t e = shake_feed(s, *now, true);
        strongest = e > strongest ? e : strongest;
    }
    return strongest;
}

int main(void)
{
    const int one_way[] = { 100, 150, 220, 300 };
    const int once_back[] = { 100, 200, 100 };
    const int back_and_forth[] = { 100, 200, 100, 200 };
    const int jitter[] = { 100, 120, 100, 120, 100, 120, 100 };
    assert(strokes(one_way, 4) == 0);
    assert(strokes(once_back, 3) == 0);
    assert(strokes(back_and_forth, 4) == 1);
    assert(strokes(jitter, 7) == 0);

    shake_t s = { 0 };
    int64_t now = 5000000;
    assert(shake_feed(&s, now, false) == SHAKE_NONE);
    assert(shake_feed(&s, now, true) == SHAKE_JOLT);

    shake_t d = { 0 };
    now = 5000000;
    assert(shake_for(&d, &now, 1600) == SHAKE_DIZZY);
    now += 2000000;
    assert(shake_for(&d, &now, 160) == SHAKE_JOLT);
    now += 2000000;
    assert(shake_for(&d, &now, 160) == SHAKE_SULK);
    now += 2000000;
    assert(shake_for(&d, &now, 160) == SHAKE_JOLT);

    // Des secousses très espacées ne fâchent pas.
    shake_t far = { 0 };
    now = 5000000;
    for (int i = 0; i < 5; i++, now += 40000000) {
        assert(shake_feed(&far, now, true) == SHAKE_JOLT);
    }

    assert(!gesture_upside_down(16464, -1610, 620));
    assert(!gesture_upside_down(0, 0, 16384));
    assert(!gesture_upside_down(-3000, 16384, 0));
    assert(gesture_upside_down(-16061, -1385, -1575));
    assert(gesture_upside_down(-15000, -1161, -1687));
    puts("gestes : tout passe");
    return 0;
}
