#pragma once

#include "esp_err.h"
#include "face.h"

esp_err_t presence_start(void);
void presence_show_mood(face_state_t state);
// Met en veille sans attendre ; sans effet pendant une conversation.
// Réapplique la luminosité réglée.
void presence_apply_brightness(void);
void presence_sleep(void);
