#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// on_done est appelé quand la réponse a été entièrement jouée, jamais après une interruption.
esp_err_t playback_start(void (*on_done)(void));
// Change à chaque interruption : un bloc décodé avant celle-ci est refusé.
uint32_t playback_generation(void);
bool playback_push(uint32_t generation, const int16_t *samples, int count);
void playback_finish(void);
void playback_abort(void);
bool playback_active(void);
// Attente au milieu d'une réponse : ce qui est déjà reçu est joué, puis on_quiet est appelée au lieu
// de la fin de réponse, qui rouvrirait le micro. L'attente dure jusqu'à playback_resume().
void playback_hold(void (*on_quiet)(void));
void playback_resume(void);
