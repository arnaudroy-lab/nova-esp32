#include "festive.h"

// Avant cela, l'horloge n'a jamais été réglée : mieux vaut le visage normal.
#define FIRST_YEAR 2024

bool festive_active(festive_mode_t mode, int year, int month, int day)
{
    if (mode == FESTIVE_ALWAYS) {
        return true;
    }
    if (mode == FESTIVE_NEVER || year < FIRST_YEAR) {
        return false;
    }
    return month == 12 || (month == 1 && day <= 5);
}

bool festive_new_year(festive_mode_t mode, int year, int month, int day, int hour, int minute)
{
    return mode != FESTIVE_NEVER && year >= FIRST_YEAR && month == 1 && day == 1 && hour == 0 && minute < 10;
}
