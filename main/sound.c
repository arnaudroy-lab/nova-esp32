#include "sound.h"

#include <math.h>
#include <stddef.h>

#define RATE 24000
#define AMPLITUDE 10000.0f
// Fondu aux deux bouts de chaque note : sans lui, le haut-parleur claque.
#define FADE_SAMPLES (RATE * 8 / 1000)
// Silence final : couper la sortie aussitôt tronquait la dernière note restée dans les tampons.
#define TAIL_MS 100

typedef struct {
    int16_t from_hz;    // 0 : silence
    int16_t to_hz;      // glissement linéaire jusqu'à cette hauteur
    int16_t ms;         // 0 : fin du son
} note_t;

static const note_t k_happy[] = { { 660, 660, 90 }, { 880, 880, 90 }, { 1175, 1175, 160 }, { 0 } };
static const note_t k_sad[] = { { 520, 480, 250 }, { 0, 0, 60 }, { 420, 300, 450 }, { 0 } };
static const note_t k_surprised[] = { { 400, 1500, 180 }, { 1500, 1500, 90 }, { 0 } };
// Grondement en alternance rapide. À 200 Hz et moins, le petit haut-parleur ne restituait rien.
static const note_t k_angry[] = { { 620, 600, 60 }, { 440, 430, 60 }, { 620, 600, 60 }, { 440, 430, 60 },
                                  { 0, 0, 50 },     { 540, 360, 300 }, { 0 } };
static const note_t k_sleepy[] = { { 600, 420, 300 }, { 420, 250, 500 }, { 0 } };
static const note_t k_confused[] = { { 500, 700, 160 }, { 0, 0, 60 }, { 600, 420, 160 }, { 420, 800, 180 }, { 0 } };
static const note_t k_love[] = { { 784, 784, 120 }, { 988, 988, 120 }, { 1318, 1318, 120 }, { 1568, 1568, 260 }, { 0 } };
static const note_t k_dizzy[] = { { 500, 900, 130 }, { 900, 500, 130 }, { 500, 900, 130 }, { 900, 500, 130 },
                                  { 500, 300, 250 }, { 0 } };
static const note_t k_sulk[] = { { 330, 300, 180 }, { 0, 0, 80 }, { 250, 180, 380 }, { 0 } };
static const note_t k_upside[] = { { 1200, 900, 90 }, { 0, 0, 40 }, { 1000, 700, 90 }, { 0, 0, 40 },
                                   { 800, 400, 180 }, { 0 } };
static const note_t k_yawn[] = { { 300, 620, 350 }, { 620, 220, 650 }, { 0 } };
static const note_t k_wink[] = { { 1200, 1200, 60 }, { 0, 0, 40 }, { 1800, 1800, 90 }, { 0 } };

static const note_t k_ring[] = { { 1047, 1047, 140 }, { 0, 0, 70 }, { 1047, 1047, 140 }, { 0, 0, 70 },
                                 { 1319, 1319, 300 }, { 0 } };

// Les premières notes de « Vive le vent ».
static const note_t k_jingle[] = { { 659, 659, 100 }, { 0, 0, 30 }, { 659, 659, 100 }, { 0, 0, 30 }, { 659, 659, 180 },
                                   { 0, 0, 50 },      { 659, 659, 100 }, { 0, 0, 30 }, { 659, 659, 100 }, { 0, 0, 30 },
                                   { 659, 659, 180 }, { 0, 0, 50 },      { 659, 659, 100 }, { 0, 0, 20 }, { 784, 784, 100 },
                                   { 0, 0, 20 },      { 523, 523, 100 }, { 0, 0, 20 }, { 587, 587, 100 }, { 0, 0, 20 },
                                   { 659, 659, 250 }, { 0 } };

static const note_t *const k_sounds[] = {
    [FACE_HAPPY] = k_happy,     [FACE_SAD] = k_sad,       [FACE_SURPRISED] = k_surprised,
    [FACE_ANGRY] = k_angry,     [FACE_SLEEPY] = k_sleepy, [FACE_CONFUSED] = k_confused,
    [FACE_LOVE] = k_love,       [FACE_DIZZY] = k_dizzy,   [FACE_SULK] = k_sulk,
    [FACE_UPSIDE] = k_upside,   [FACE_YAWN] = k_yawn,     [FACE_WINK] = k_wink,
};

// La demande vient de n'importe quelle tâche ; la lecture n'avance que dans la tâche audio.
static const note_t *volatile s_request;
static const note_t *volatile s_note;
static volatile bool s_stop;
static int s_position;
static int s_tail;
static float s_phase;
static volatile bool s_festive;

void sound_set_festive(bool festive)
{
    s_festive = festive;
}

void sound_play(face_state_t state)
{
    if ((size_t)state < sizeof(k_sounds) / sizeof(k_sounds[0]) && k_sounds[state] != NULL) {
        s_request = s_festive && state == FACE_HAPPY ? k_jingle : k_sounds[state];
    }
}

void sound_play_ring(void)
{
    s_request = k_ring;
}

void sound_stop(void)
{
    s_request = NULL;
    s_stop = true;
}

bool sound_active(void)
{
    return s_request != NULL || (s_note != NULL && !s_stop);
}

int sound_next(int16_t *samples, int count)
{
    if (s_stop) {
        s_stop = false;
        s_note = NULL;
    }
    if (s_request != NULL) {
        s_note = s_request;
        s_request = NULL;
        s_position = 0;
        s_tail = 0;
        s_phase = 0.0f;
    }
    const note_t *note = s_note;
    int made = 0;
    while (note != NULL && made < count) {
        if (note->ms == 0) {
            if (s_tail >= RATE * TAIL_MS / 1000) {
                note = NULL;
                break;
            }
            samples[made++] = 0;
            s_tail++;
            continue;
        }
        const int length = RATE * note->ms / 1000;
        float value = 0.0f;
        if (note->from_hz != 0) {
            const float hz = note->from_hz + (float)(note->to_hz - note->from_hz) * s_position / length;
            s_phase += 6.2831853f * hz / RATE;
            if (s_phase > 6.2831853f) {
                s_phase -= 6.2831853f;
            }
            const int edge = s_position < length - s_position ? s_position : length - s_position;
            const float gain = edge < FADE_SAMPLES ? (float)edge / FADE_SAMPLES : 1.0f;
            // Un peu d'octave : une sinusoïde pure sonne terne et les graves passent mal.
            value = (sinf(s_phase) + 0.2f * sinf(2.0f * s_phase)) * gain * AMPLITUDE;
        }
        samples[made++] = (int16_t)value;
        if (++s_position >= length) {
            s_position = 0;
            note++;
        }
    }
    s_note = note;
    return made;
}
