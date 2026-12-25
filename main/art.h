#pragma once

#include <stdint.h>

// Dessins du thème de fête, calculés en mémoire. Pixels bleu, vert, rouge, opacité ; le tampon doit
// faire largeur × hauteur × 4 octets.
#define ART_HAT_W 220
#define ART_HAT_H 100

void art_paint_hat(uint8_t *bgra);
void art_paint_star(uint8_t *bgra, int size);
