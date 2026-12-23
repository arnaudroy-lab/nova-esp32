#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t audio_init(void);
// De 0 à 100. Le défaut correspond au niveau d'origine.
#define AUDIO_VOLUME_DEFAULT 70
void audio_set_volume(int volume);
int audio_get_volume(void);
// Volume minimal temporaire, pour la sonnerie ; 0 le retire. Le réglage n'est pas modifié.
void audio_set_floor(int volume);
void audio_set_input(bool enable);
void audio_set_output(bool enable);
int audio_read(int16_t *samples, int count);
int audio_write(const int16_t *samples, int count);
