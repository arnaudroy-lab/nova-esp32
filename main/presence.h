#pragma once

#include "esp_err.h"
#include "face.h"

esp_err_t presence_start(void);
void presence_show_mood(face_state_t state);
