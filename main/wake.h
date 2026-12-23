#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t wake_start(void);
bool wake_ready(void);
// Le micro tourne à 24 kHz ; le détecteur attend du 16 kHz.
void wake_feed(const int16_t *samples, int count);
bool wake_take(void);
// Désactivé, le micro reste coupé au repos ; maintenir l'écran permet toujours de parler.
void wake_set_enabled(bool enabled);
bool wake_enabled(void);
