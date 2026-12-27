#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "prefs.h"

int main(void)
{
    prefs_t p;
    prefs_defaults(&p);
    // Les valeurs par défaut sont celles qui étaient écrites dans le code.
    assert(p.wait_s == 6 && p.follow_s == 8 && p.silence_ms == 900 && p.question_s == 15);
    assert(p.wake_level == PREFS_LEVEL_NORMAL && p.mic_level == PREFS_LEVEL_NORMAL);
    assert(p.sleep_s == 90 && p.bright == 80 && p.dim == 16 && p.ring_s == 60 && p.hermes_s == 75);
    assert(strcmp(prefs_voice_name(p.voice), "Kore") == 0);

    assert(prefs_set(&p, "wait_s", 10) && p.wait_s == 10);
    // Hors limites : refusé sans rien changer, pour ne pas rendre Nova inutilisable.
    assert(!prefs_set(&p, "wait_s", 0) && p.wait_s == 10);
    assert(!prefs_set(&p, "bright", 0));
    assert(!prefs_set(&p, "hermes_s", 600));
    assert(!prefs_set(&p, "wait_s", -1));
    assert(!prefs_set(&p, "wait_s", 65546));
    assert(!prefs_set(&p, "inconnu", 1));
    assert(prefs_set(&p, "voice", 1) && strcmp(prefs_voice_name(p.voice), "Puck") == 0);
    assert(!prefs_set(&p, "voice", 99));
    assert(strcmp(prefs_voice_name(99), "Kore") == 0);

    // Une valeur enregistrée devenue invalide revient à sa valeur par défaut, les autres restent.
    p.bright = 0;
    prefs_sanitize(&p);
    assert(p.bright == 80 && p.wait_s == 10);

    // Sensibilité forte : seuil de réveil plus bas et voix plus faible acceptée.
    assert(prefs_wake_threshold(PREFS_LEVEL_HIGH) < prefs_wake_threshold(PREFS_LEVEL_NORMAL));
    assert(prefs_wake_threshold(PREFS_LEVEL_LOW) > prefs_wake_threshold(PREFS_LEVEL_NORMAL));
    assert(prefs_mic_scale(400, PREFS_LEVEL_NORMAL) == 400);
    assert(prefs_mic_scale(400, PREFS_LEVEL_HIGH) < 400);
    assert(prefs_mic_scale(400, PREFS_LEVEL_LOW) > 400);

    puts("prefs : ok");
    return 0;
}
