// cc -Imain test/test_sound.c main/sound.c -lm -o /tmp/test_sound && /tmp/test_sound
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "sound.h"

// Joue jusqu'au bout et rend le nombre d'échantillons ; vérifie l'amplitude au passage.
static int drain(int *peak)
{
    int16_t block[256];
    int total = 0;
    *peak = 0;
    for (int got; (got = sound_next(block, 256)) > 0;) {
        for (int i = 0; i < got; i++) {
            *peak = abs(block[i]) > *peak ? abs(block[i]) : *peak;
        }
        total += got;
        assert(total < 24000 * 2);
    }
    return total;
}

int main(void)
{
    const face_state_t with_sound[] = { FACE_HAPPY, FACE_SAD,  FACE_SURPRISED, FACE_ANGRY, FACE_SLEEPY, FACE_CONFUSED,
                                        FACE_LOVE,  FACE_DIZZY, FACE_SULK,     FACE_UPSIDE, FACE_YAWN,  FACE_WINK };
    int peak = 0;
    for (size_t i = 0; i < sizeof(with_sound) / sizeof(with_sound[0]); i++) {
        sound_play(with_sound[i]);
        assert(sound_active());
        const int total = drain(&peak);
        assert(total > 2400);
        assert(peak > 3000 && peak <= 12000);
        assert(!sound_active());
    }

    sound_play_ring();
    assert(drain(&peak) > 2400 && peak > 3000);

    // Carillon de fête : plus long que le son habituel de la joie.
    sound_play(FACE_HAPPY);
    const int usual = drain(&peak);
    sound_set_festive(true);
    sound_play(FACE_HAPPY);
    assert(drain(&peak) > usual && peak > 3000 && peak <= 12000);
    sound_set_festive(false);

    // Les états de conversation restent muets.
    sound_play(FACE_LISTENING);
    assert(!sound_active() && drain(&peak) == 0);

    // Arrêt avant le premier bloc, puis en cours de route.
    sound_play(FACE_HAPPY);
    sound_stop();
    assert(!sound_active() && drain(&peak) == 0);
    int16_t block[256];
    sound_play(FACE_SAD);
    assert(sound_next(block, 256) == 256);
    sound_stop();
    assert(sound_next(block, 256) == 0 && !sound_active());

    puts("sons : OK");
    return 0;
}
