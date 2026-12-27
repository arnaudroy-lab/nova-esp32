#pragma once

#include <stdbool.h>
#include <stdint.h>

// Paramètres réglables depuis la page. Logique sans matériel : elle se teste sur l'ordinateur.

enum { PREFS_LEVEL_LOW, PREFS_LEVEL_NORMAL, PREFS_LEVEL_HIGH };

// Enregistrée telle quelle sur la carte : ajouter les nouveaux champs à la fin.
typedef struct {
    uint16_t wait_s;      // délai pour commencer à parler après « Hey Nova »
    uint16_t follow_s;    // délai pour répondre à Nova
    uint16_t silence_ms;  // silence qui termine la phrase
    uint16_t question_s;  // durée maximale d'une question
    uint16_t wake_level;  // sensibilité de « Hey Nova »
    uint16_t mic_level;   // sensibilité à la voix
    uint16_t sleep_s;     // mise en veille
    uint16_t bright;      // luminosité, en %
    uint16_t dim;         // luminosité en veille, en %
    uint16_t voice;       // indice de la voix de Gemini
    uint16_t ring_s;      // durée de la sonnerie
    uint16_t hermes_s;    // attente maximale de Hermes
} prefs_t;

void prefs_defaults(prefs_t *prefs);
// Faux si le nom est inconnu ou la valeur hors limites ; rien ne change alors.
bool prefs_set(prefs_t *prefs, const char *name, int value);
// Remet par défaut chaque valeur hors limites.
void prefs_sanitize(prefs_t *prefs);
int prefs_count(void);
// Nom et valeur du paramètre d'indice donné.
const char *prefs_item(const prefs_t *prefs, int index, int *value);
const char *prefs_voice_name(int voice);
float prefs_wake_threshold(int level);
// Ajuste un seuil du micro : plus la sensibilité est forte, plus il est bas.
int prefs_mic_scale(int threshold, int level);
