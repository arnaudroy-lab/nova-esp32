#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FACE_IDLE = 0,
    FACE_HAPPY,
    FACE_SAD,
    FACE_SURPRISED,
    FACE_ANGRY,
    FACE_SLEEPY,
    FACE_CONFUSED,
    FACE_LISTENING,
    FACE_THINKING,
    FACE_SPEAKING,
    FACE_ERROR,
    FACE_LOVE,
    FACE_DIZZY,
    FACE_SULK,
    FACE_UPSIDE,
    FACE_YAWN,
    FACE_WINK,
} face_state_t;

void face_create(void);
void face_set_state(face_state_t state);
face_state_t face_get_state(void);
void face_set_banner(const char *title, const char *detail);
// Message du réglage Wi-Fi, prioritaire sur les autres tant qu'il n'est pas retiré (title NULL).
void face_set_setup_info(const char *title, const char *detail);
// Mot en haut de l'écran pour un rappel qui sonne ; indépendant des autres messages. NULL l'efface.
void face_set_note(const char *title, const char *detail);
void face_set_clock(const char *hhmm);
void face_set_caption(const char *text);
void face_set_speech_level(uint8_t level);
typedef void (*face_talk_cb_t)(bool holding);
void face_set_talk_handler(face_talk_cb_t handler);
void face_set_look(int16_t x, int16_t y);
void face_note_activity(void);
// Réaction à un geste, ignorée pendant une conversation ou une erreur. Une durée nulle dure
// jusqu'au prochain changement d'état.
bool face_react(face_state_t state, int duration_ms);
int64_t face_last_activity_us(void);
