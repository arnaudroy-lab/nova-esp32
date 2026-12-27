#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "face.h"

// Ces rappels viennent surtout de la tâche WebSocket, dont la pile est en PSRAM : pas de NVS dedans.
typedef struct {
    void (*audio)(uint32_t generation, const int16_t *samples, int count);
    void (*turn_complete)(void);
    void (*mood)(face_state_t mood);
    void (*failed)(void);
    // Une demande à Hermes commence ou se termine : l'écran le montre.
    void (*assistant)(bool busy);
} gemini_events_t;

esp_err_t gemini_init(const gemini_events_t *events);
// Bloque jusqu'à la session prête. Lit la clé en NVS : pile en RAM interne obligatoire.
bool gemini_open(void);
void gemini_close(void);
// Vrai si la session ouverte, au repos, n'utilise plus la voix choisie.
bool gemini_voice_stale(void);
bool gemini_ready(void);
bool gemini_is_open(void);

void gemini_activity_start(void);
void gemini_activity_end(void);
void gemini_audio_reset(void);
// Échantillons à 24 kHz, 100 ms au plus.
void gemini_send_audio(const int16_t *samples, int count);

// Envoie une question écrite et attend une réponse parlée. Faux sans session.
bool gemini_send_question(const char *text);

bool gemini_reply_pending(void);
// Vrai si la réponse attendue ne donne plus de nouvelles.
bool gemini_reply_stalled(void);
// Ignore le reste de la réponse en cours sans fermer la session, pour garder la conversation.
void gemini_cancel_reply(void);
