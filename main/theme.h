#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "festive.h"

// État du thème de fête sur la carte : choix enregistré et date de l'horloge.
void theme_init(void);
festive_mode_t theme_mode(void);
esp_err_t theme_set_mode(festive_mode_t mode);
bool theme_active(void);
bool theme_new_year(void);
