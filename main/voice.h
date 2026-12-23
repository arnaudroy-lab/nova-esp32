#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t voice_start(void);
void voice_set_talking(bool talking);
// Coupe la réponse en cours ou attendue. Faux s'il n'y avait rien à couper.
bool voice_interrupt(void);
bool voice_can_talk(void);
