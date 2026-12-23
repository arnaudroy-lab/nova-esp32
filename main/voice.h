#pragma once

#include <stdbool.h>

#include "esp_err.h"

// Octets ; la page limite la saisie à 200 caractères, soit 800 au pire.
#define VOICE_QUESTION_MAX 800

esp_err_t voice_start(void);
void voice_set_talking(bool talking);
// Coupe la réponse en cours ou attendue. Faux s'il n'y avait rien à couper.
bool voice_interrupt(void);
bool voice_can_talk(void);
// Question tapée sur la page : Nova répond à voix haute. Faux si elle écoute déjà ou ne peut pas parler.
bool voice_ask_text(const char *text);
