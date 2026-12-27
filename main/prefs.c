#include "prefs.h"

#include <stddef.h>
#include <string.h>

static const char *const VOICES[] = { "Kore", "Puck", "Charon", "Fenrir", "Aoede", "Leda", "Orus", "Zephyr" };
#define VOICE_COUNT ((int)(sizeof(VOICES) / sizeof(VOICES[0])))

#define ITEM(field, low, high, normal) { #field, offsetof(prefs_t, field), low, high, normal }

static const struct {
    const char *name;
    size_t offset;
    int low;
    int high;
    int normal;
} ITEMS[] = {
    ITEM(wait_s, 3, 15, 6),
    ITEM(follow_s, 3, 20, 8),
    ITEM(silence_ms, 500, 3000, 900),
    ITEM(question_s, 5, 30, 15),
    ITEM(wake_level, PREFS_LEVEL_LOW, PREFS_LEVEL_HIGH, PREFS_LEVEL_NORMAL),
    ITEM(mic_level, PREFS_LEVEL_LOW, PREFS_LEVEL_HIGH, PREFS_LEVEL_NORMAL),
    ITEM(sleep_s, 30, 1800, 90),
    ITEM(bright, 20, 100, 80),
    ITEM(dim, 0, 50, 16),
    ITEM(voice, 0, VOICE_COUNT - 1, 0),
    ITEM(ring_s, 10, 300, 60),
    // Cloudflare coupe vers 100 s : au-delà, attendre ne servirait à rien.
    ITEM(hermes_s, 20, 95, 75),
};
#define ITEM_COUNT ((int)(sizeof(ITEMS) / sizeof(ITEMS[0])))

static uint16_t *field(prefs_t *prefs, int index)
{
    return (uint16_t *)((char *)prefs + ITEMS[index].offset);
}

static bool in_range(int index, int value)
{
    return value >= ITEMS[index].low && value <= ITEMS[index].high;
}

void prefs_defaults(prefs_t *prefs)
{
    for (int i = 0; i < ITEM_COUNT; i++) {
        *field(prefs, i) = (uint16_t)ITEMS[i].normal;
    }
}

bool prefs_set(prefs_t *prefs, const char *name, int value)
{
    for (int i = 0; i < ITEM_COUNT; i++) {
        if (strcmp(name, ITEMS[i].name) == 0) {
            if (!in_range(i, value)) {
                return false;
            }
            *field(prefs, i) = (uint16_t)value;
            return true;
        }
    }
    return false;
}

void prefs_sanitize(prefs_t *prefs)
{
    for (int i = 0; i < ITEM_COUNT; i++) {
        if (!in_range(i, *field(prefs, i))) {
            *field(prefs, i) = (uint16_t)ITEMS[i].normal;
        }
    }
}

int prefs_count(void)
{
    return ITEM_COUNT;
}

const char *prefs_item(const prefs_t *prefs, int index, int *value)
{
    *value = *(const uint16_t *)((const char *)prefs + ITEMS[index].offset);
    return ITEMS[index].name;
}

const char *prefs_voice_name(int voice)
{
    return VOICES[voice >= 0 && voice < VOICE_COUNT ? voice : 0];
}

float prefs_wake_threshold(int level)
{
    return level == PREFS_LEVEL_HIGH ? 0.46f : level == PREFS_LEVEL_LOW ? 0.60f : 0.52f;
}

int prefs_mic_scale(int threshold, int level)
{
    const int percent = level == PREFS_LEVEL_HIGH ? 70 : level == PREFS_LEVEL_LOW ? 150 : 100;
    return threshold * percent / 100;
}
