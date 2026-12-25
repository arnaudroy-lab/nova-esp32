#include "art.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

typedef struct {
    float x;
    float y;
} point_t;

static bool in_polygon(float x, float y, const point_t *p, int count)
{
    bool inside = false;
    for (int i = 0, j = count - 1; i < count; j = i++) {
        if ((p[i].y > y) != (p[j].y > y) &&
            x < (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y) + p[i].x) {
            inside = !inside;
        }
    }
    return inside;
}

static bool in_disc(float x, float y, float cx, float cy, float r)
{
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

// Couleur du bonnet en un point ; faux s'il n'y a rien à cet endroit.
static bool hat_at(float x, float y, uint32_t *color)
{
    static const point_t body[] = { { 32, 80 },  { 60, 38 },  { 96, 12 },  { 138, 5 }, { 172, 20 },
                                    { 190, 46 }, { 170, 52 }, { 158, 36 }, { 146, 32 }, { 188, 80 } };
    // Bourrelet de fourrure : un rectangle aux bouts ronds.
    const float nearest = x < 31 ? 31 : (x > 189 ? 189 : x);
    if (in_disc(x, y, nearest, 85, 13) || in_disc(x, y, 181, 56, 15)) {
        *color = 0xF4F1EA;
        return true;
    }
    if (in_polygon(x, y, body, sizeof(body) / sizeof(body[0]))) {
        // Le côté droit, plus sombre, donne du volume.
        *color = x > 135 ? 0xC01822 : 0xE4242E;
        return true;
    }
    return false;
}

static bool star_at(float x, float y, float size, uint32_t *color)
{
    point_t p[10];
    for (int i = 0; i < 10; i++) {
        const float angle = -1.5707963f + i * 0.62831853f;
        const float r = (i % 2 == 0 ? 0.50f : 0.22f) * size;
        p[i] = (point_t){ size / 2 + r * cosf(angle), size / 2 + r * sinf(angle) };
    }
    *color = 0xFFD24A;
    return in_polygon(x, y, p, 10);
}

// Quatre points par pixel : les bords restent lisses sur l'écran.
static void paint(uint8_t *bgra, int width, int height, int star_size)
{
    memset(bgra, 0, (size_t)width * height * 4);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int hits = 0;
            uint32_t color = 0;
            for (int s = 0; s < 4; s++) {
                const float sx = x + 0.25f + 0.5f * (s % 2);
                const float sy = y + 0.25f + 0.5f * (s / 2);
                uint32_t here;
                if (star_size > 0 ? star_at(sx, sy, (float)star_size, &here) : hat_at(sx, sy, &here)) {
                    color = here;
                    hits++;
                }
            }
            if (hits > 0) {
                uint8_t *px = bgra + (size_t)(y * width + x) * 4;
                px[0] = color & 0xFF;
                px[1] = (color >> 8) & 0xFF;
                px[2] = (color >> 16) & 0xFF;
                px[3] = (uint8_t)(hits * 255 / 4);
            }
        }
    }
}

void art_paint_hat(uint8_t *bgra)
{
    paint(bgra, ART_HAT_W, ART_HAT_H, 0);
}

void art_paint_star(uint8_t *bgra, int size)
{
    paint(bgra, size, size, size);
}
