#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "alarms.h"
#include "esp_err.h"

// Minuteurs et alarmes de la carte : une seule liste pour la voix et la page web.
// Sans accès à la flash, ces fonctions s'appellent depuis n'importe quelle tâche.

// Liste prête à être lue ; à appeler avant la page web, qui l'interroge dès sa mise en service.
esp_err_t reminder_init(void);
// Surveille les échéances ; à appeler une fois l'écran, le son et la voix démarrés.
esp_err_t reminder_start(void);
// Numéro créé, ou 0 : liste pleine, valeur refusée ou heure inconnue.
// text peut être NULL ; il est dit à voix haute à l'échéance.
int reminder_add_timer(int seconds, const char *text);
int reminder_add_alarm(int hour, int minute, bool daily, const char *text, bool bulletin);
// Ville de la météo du bulletin. Écrit en flash : pile en RAM interne obligatoire.
bool reminder_set_city(const char *city);
bool reminder_remove(int id);
int reminder_clear(void);
// {"sonne":false,"ville":"","liste":[...]} ; lu par la page et par Gemini. À libérer avec free().
char *reminder_json(void);
bool reminder_ringing(void);
void reminder_stop(void);
