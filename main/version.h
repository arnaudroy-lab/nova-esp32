#pragma once

#include <stdbool.h>

// Vrai si « candidate » (ex. « v1.2.0 ») est plus récente que « current ». Toute version illisible
// vaut faux : mieux vaut ne rien proposer que d'installer n'importe quoi.
bool version_newer(const char *candidate, const char *current);
