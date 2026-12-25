#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "face.h"

// Petits sons des émotions, calculés à la volée : aucun fichier à stocker.

// Demande le son d'une émotion ; remplace celui en cours. Sans effet pour les autres états.
void sound_play(face_state_t state);
void sound_play_ring(void);
// En période de fête, la joie joue un carillon.
void sound_set_festive(bool festive);
void sound_stop(void);
bool sound_active(void);
// Bloc suivant à 24 kHz pour la tâche de lecture ; 0 quand il n'y a plus rien à jouer.
int sound_next(int16_t *samples, int count);
