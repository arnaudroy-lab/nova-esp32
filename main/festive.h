#pragma once

#include <stdbool.h>

// Choix de l'utilisateur ; les valeurs sont enregistrées en flash, ne pas les renuméroter.
typedef enum { FESTIVE_AUTO, FESTIVE_ALWAYS, FESTIVE_NEVER } festive_mode_t;

// month de 1 à 12. En automatique : du 1er décembre au 5 janvier. year sert à écarter une horloge
// pas encore réglée.
bool festive_active(festive_mode_t mode, int year, int month, int day);
// Les dix premières minutes de l'année.
bool festive_new_year(festive_mode_t mode, int year, int month, int day, int hour, int minute);
