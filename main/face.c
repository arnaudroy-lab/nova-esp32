#include "face.h"
#include "art.h"
#include "audio.h"
#include "gestures.h"
#include "net.h"
#include "release.h"
#include "reminder.h"
#include "sound.h"
#include "theme.h"
#include "wake.h"
#include "voice.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lvgl.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

LV_FONT_DECLARE(font_fr_16);

static const char *TAG = "face";

// Le visage occupe tout l'écran rond : plus de couronne claire autour du disque.
#define FACE_SIZE 412
#define FACE_DESIGN 348
// Les traits remplissent davantage le cercle : la photo montrait encore trop de marge.
#define FACE_LAYOUT 640

// Palette inversée : fond et visage partagent la même couleur sombre.
#define FACE_SKIN 0x1C1C1C
#define FACE_INK 0xF4F1EA
// Thème de fête : fond rouge sombre, iris et clin d'œil dorés.
#define FACE_SKIN_FESTIVE 0x3A0A10
#define WINK_COLOR 0x50A0E0
#define WINK_COLOR_FESTIVE 0xFFC040
// Flocons ; les mêmes points servent d'étincelles au Nouvel An.
#define FLAKES 10
#define SPARKS 16
// Œil rond, proche de la photo : iris bleu, grande pupille, deux reflets.
#define EYE_PX 148
#define EYE_CENTER_X 82
#define EYE_CENTER_Y -28
#define BROW_W 92
#define BROW_H 38
#define PUPIL_TRAVEL 22
// Glissement : distance avant de le distinguer d'un maintien, puis course d'un cran.
#define SWIPE_START_PX 36
#define SWIPE_STEP_PX 32
#define VOLUME_STEP 10
#define LOVE_MS 2200
#define PARTICLES 5
#define SPRITE_PX 40

// Les poses sont dessinées pour 348 px. On les agrandit au-delà de l'ancien visage.
static int16_t scaled(int16_t value)
{
    return (int16_t)(((int)value * FACE_LAYOUT) / FACE_DESIGN);
}

typedef struct {
    int16_t eye_w;
    int16_t eye_h;
    int16_t gaze_x;
    int16_t gaze_y;
    int16_t lid;
    int16_t cheek;
    int16_t brow_y;
    int16_t brow_tilt;
    int16_t brow_split;
    int16_t mouth;
    int16_t mouth_w;
    int16_t mouth_h;
    int16_t bounce;
    int16_t shake;
    int16_t tilt;
} face_pose_t;

enum {
    MOUTH_FLAT = 0,
    MOUTH_SMILE,
    MOUTH_FROWN,
    MOUTH_OPEN,
    MOUTH_O,
};

static lv_obj_t *s_face;
static lv_obj_t *s_eye_l;
static lv_obj_t *s_eye_r;
static uint16_t *s_iris;
static uint16_t *s_iris_shown;
static lv_image_dsc_t s_iris_dsc;
static int16_t s_eye_lid = -1;
static int16_t s_eye_cheek = -1;
static int16_t s_eye_gaze_x = 0x7FFF;
static int16_t s_eye_gaze_y = 0x7FFF;
static int16_t s_eye_pupil = -1;
static lv_obj_t *s_mouth_bar;
static lv_obj_t *s_mouth_arc;
static lv_obj_t *s_mouth_o;
static lv_obj_t *s_banner_title;
static lv_obj_t *s_banner_detail;
static lv_obj_t *s_note_title;
static lv_obj_t *s_note_detail;
static uint8_t s_speech_level;
static uint32_t s_skin = FACE_SKIN;
static bool s_festive;
static lv_obj_t *s_hat;
static lv_obj_t *s_sparks[SPARKS];
static lv_obj_t *s_year_label;
static lv_image_dsc_t s_hat_dsc;
static lv_image_dsc_t s_star_dsc;

static face_state_t s_state = FACE_IDLE;
static face_pose_t s_pose;
static face_pose_t s_target;

static int64_t s_state_started_us;
static int64_t s_next_blink_us;
static int64_t s_blink_until_us;
// Le bas ne remonte que pendant un clignement, pas quand une émotion baisse la paupière.
static bool s_blinking;
static int64_t s_blink_started_us;
static int64_t s_next_glance_us;
static int64_t s_glance_until_us;
static int64_t s_press_started_us;
static int64_t s_demo_until_us;
static face_state_t s_demo_next = FACE_IDLE;
static bool s_pressed;
static bool s_hold_latched;
static bool s_release_pending;
static int64_t s_release_us;
static uint32_t s_phase;
static face_talk_cb_t s_talk;
static int16_t s_look_x;
static int16_t s_look_y;
static int64_t s_last_activity_us;
static lv_obj_t *s_volume_arc;
static lv_obj_t *s_volume_label;
// Pastille « nouvelle version disponible ».
static lv_obj_t *s_update_dot;
static lv_obj_t *s_ip_label;
static bool s_setup_info;
static int64_t s_volume_until_us;
static lv_point_t s_press_point;
static int32_t s_swipe_anchor_y;
static bool s_swiping;
static caress_t s_caress;
static bool s_stroking;
static bool s_wink_left;
static int64_t s_react_until_us;
static uint8_t *s_spiral;
static lv_obj_t *s_wink_arc;
static lv_obj_t *s_brows[2];
static lv_obj_t *s_particles[PARTICLES];
static lv_image_dsc_t s_heart_dsc;
static lv_image_dsc_t s_zed_dsc;
static lv_image_dsc_t s_drop_dsc;

// Syllabes irrégulières : une bouche qui s'ouvre toujours pareil paraît mécanique.
static const uint8_t k_talk[] = { 6, 11, 17, 12, 7, 15, 19, 10, 5, 9, 16, 8, 4, 13, 18, 9 };

static int16_t ease_toward(int16_t from, int16_t to, int16_t divisor)
{
    const int16_t delta = (int16_t)(to - from);
    if (delta == 0) {
        return from;
    }
    // Une part du reste accélère le départ et adoucit l'arrivée.
    int16_t step = (int16_t)(delta / divisor);
    if (step == 0) {
        step = delta > 0 ? 1 : -1;
    }
    return (int16_t)(from + step);
}

static int16_t wave(uint32_t phase, uint32_t period, int16_t amp)
{
    const int16_t angle = (int16_t)((phase % period) * 360 / period);
    return (int16_t)((lv_trigo_sin(angle) * amp) / 32767);
}

static face_pose_t pose_for_state(face_state_t state)
{
    switch (state) {
    case FACE_HAPPY:
        return (face_pose_t){ 40, 32, 0, 2, 10, 52, -12, 0, 0, MOUTH_SMILE, 82, 38, 0, 0, 0 };
    case FACE_SAD:
        return (face_pose_t){ 32, 56, 0, 12, 34, 0, 8, -18, 0, MOUTH_FROWN, 56, 28, 0, 0, 0 };
    case FACE_SURPRISED:
        return (face_pose_t){ 48, 80, 0, -6, 0, 0, -18, 0, 0, MOUTH_O, 30, 30, 0, 0, 0 };
    case FACE_ANGRY:
        return (face_pose_t){ 38, 28, 0, 4, 34, 0, 10, 24, 0, MOUTH_FROWN, 56, 28, 0, 0, 0 };
    case FACE_SLEEPY:
        return (face_pose_t){ 36, 50, 0, 8, 62, 0, 6, -8, 0, MOUTH_FLAT, 26, 7, 0, 0, 0 };
    case FACE_CONFUSED:
        return (face_pose_t){ 34, 60, 12, -2, 8, 0, -2, 0, 16, MOUTH_FLAT, 24, 7, 0, 0, 6 };
    case FACE_LISTENING:
        return (face_pose_t){ 42, 74, 0, 2, 0, 0, -10, 0, 0, MOUTH_OPEN, 20, 14, 0, 0, 0 };
    case FACE_THINKING:
        return (face_pose_t){ 32, 52, 14, -16, 14, 0, -8, 10, 12, MOUTH_FLAT, 22, 7, 0, 0, 0 };
    case FACE_SPEAKING:
        return (face_pose_t){ 36, 58, 0, 0, 4, 0, -2, 0, 0, MOUTH_OPEN, 34, 16, 0, 0, 0 };
    case FACE_ERROR:
        return (face_pose_t){ 40, 20, 0, 6, 28, 0, 12, 20, 0, MOUTH_FROWN, 42, 18, 0, 0, 0 };
    case FACE_LOVE:
        return (face_pose_t){ 40, 32, 0, 0, 8, 46, -12, 0, 0, MOUTH_SMILE, 90, 44, 0, 0, 0 };
    case FACE_DIZZY:
        return (face_pose_t){ 40, 68, 0, 0, 0, 0, 0, 0, 0, MOUTH_O, 24, 18, 0, 0, 0 };
    case FACE_SULK:
        return (face_pose_t){ 36, 50, 18, 6, 46, 10, 8, 12, 0, MOUTH_FROWN, 40, 22, 0, 0, 12 };
    case FACE_UPSIDE:
        return (face_pose_t){ 44, 76, 0, -20, 0, 0, -16, 0, 0, MOUTH_O, 46, 46, 0, 0, 0 };
    case FACE_YAWN:
        return (face_pose_t){ 36, 50, 0, 4, 45, 10, -4, 0, 0, MOUTH_O, 24, 24, 0, 0, 0 };
    case FACE_WINK:
        return (face_pose_t){ 34, 68, 0, 0, 0, 14, 0, 0, 0, MOUTH_SMILE, 72, 40, 0, 0, 0 };
    case FACE_IDLE:
    default:
        return (face_pose_t){ 34, 68, 0, 0, 0, 0, 0, 0, 0, MOUTH_SMILE, 36, 28, 0, 0, 0 };
    }
}

static void schedule_blink(int64_t now)
{
    const int span = (s_state == FACE_SLEEPY) ? 2200000 : 1800000;
    s_next_blink_us = now + span + (int)(esp_random() % 2400000);
}

static void schedule_glance(int64_t now)
{
    s_next_glance_us = now + 1400000 + (int)(esp_random() % 2400000);
}

static uint16_t rgb565(uint8_t red, uint8_t green, uint8_t blue)
{
    return (uint16_t)(((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3));
}

static uint8_t clamp_u8(int value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 255) {
        return 255;
    }
    return (uint8_t)value;
}

static uint16_t skin565(void)
{
    return rgb565((uint8_t)(s_skin >> 16), (uint8_t)(s_skin >> 8), (uint8_t)s_skin);
}

static void fill_iris(void)
{
    static const float blue_light[] = { 110.0f, 205.0f, 255.0f };
    static const float blue_dark[] = { 18.0f, 60.0f, 165.0f };
    static const float gold[] = { 255.0f, 226.0f, 120.0f };
    static const float amber[] = { 190.0f, 105.0f, 10.0f };
    const float center = (EYE_PX - 1) * 0.5f;
    const float radius = center - 1.0f;
    const uint16_t skin = skin565();
    for (int y = 0; y < EYE_PX; y++) {
        for (int x = 0; x < EYE_PX; x++) {
            const float dx = (float)x - center;
            const float dy = (float)y - center;
            const float dist = sqrtf(dx * dx + dy * dy);
            uint16_t pixel = skin;
            if (dist <= radius) {
                const float t = dist / radius;
                const float angle = atan2f(dy, dx);
                const float fiber = sinf(angle * 34.0f);
                const float fiber_soft = sinf(angle * 15.0f + 1.3f);
                // Le bord reste sombre, le milieu plus clair, comme un iris éclairé de face.
                float shade = 0.72f + 0.22f * (1.0f - t) + 0.11f * fiber + 0.05f * fiber_soft;
                if (t > 0.88f) {
                    shade *= 0.48f;
                }
                // Dégradé du bleu clair au centre vers le bleu foncé au bord. Au carré, pour que le
                // clair reste visible autour de la pupille.
                const float mix = t * t;
                const float *from = s_festive ? gold : blue_light;
                const float *to = s_festive ? amber : blue_dark;
                const int red = clamp_u8((int)((from[0] + (to[0] - from[0]) * mix) * shade));
                const int green = clamp_u8((int)((from[1] + (to[1] - from[1]) * mix) * shade));
                const int blue = clamp_u8((int)((from[2] + (to[2] - from[2]) * mix) * shade));
                pixel = rgb565((uint8_t)red, (uint8_t)green, (uint8_t)blue);
            }
            s_iris[y * EYE_PX + x] = pixel;
        }
    }

}

// L'iris est peint une fois : les fibres radiales coûteraient trop cher à chaque image.
static bool paint_iris(void)
{
    const size_t pixels = (size_t)EYE_PX * (size_t)EYE_PX;
    s_iris = heap_caps_malloc(pixels * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_iris == NULL) {
        ESP_LOGE(TAG, "iris impossible");
        return false;
    }

    fill_iris();

    s_iris_shown = heap_caps_malloc(pixels * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_iris_shown == NULL) {
        ESP_LOGE(TAG, "iris impossible");
        return false;
    }
    memcpy(s_iris_shown, s_iris, pixels * sizeof(uint16_t));

    memset(&s_iris_dsc, 0, sizeof(s_iris_dsc));
    s_iris_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_iris_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_iris_dsc.header.w = EYE_PX;
    s_iris_dsc.header.h = EYE_PX;
    s_iris_dsc.header.stride = EYE_PX * (int)sizeof(uint16_t);
    s_iris_dsc.data_size = (uint32_t)(pixels * sizeof(uint16_t));
    // L'image affichée est une copie : le clignement peut la masquer sans repeindre les fibres.
    s_iris_dsc.data = (const uint8_t *)s_iris_shown;
    return true;
}

typedef enum {
    SPRITE_HEART,
    SPRITE_ZED,
    SPRITE_DROP,
} sprite_t;

// Dessinées une fois en mémoire : aucune police ni fichier ne contient ces formes à cette taille.
static bool paint_sprite(lv_image_dsc_t *dsc, sprite_t shape)
{
    const size_t bytes = (size_t)SPRITE_PX * SPRITE_PX * 4;
    uint8_t *data = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (data == NULL) {
        return false;
    }
    memset(data, 0, bytes);
    for (int y = 0; y < SPRITE_PX; y++) {
        for (int x = 0; x < SPRITE_PX; x++) {
            bool inside;
            if (shape == SPRITE_HEART) {
                // Courbe du cœur : (x² + y² - 1)³ - x²y³ <= 0.
                const float hx = ((float)x - SPRITE_PX / 2) / (SPRITE_PX * 0.40f);
                const float hy = ((float)SPRITE_PX * 0.45f - (float)y) / (SPRITE_PX * 0.40f);
                const float a = hx * hx + hy * hy - 1.0f;
                inside = a * a * a - hx * hx * hy * hy * hy <= 0.0f;
            } else if (shape == SPRITE_DROP) {
                // Une goutte qui file vers le haut de l'écran, son bas réel : tête ronde devant.
                const int cx = x - SPRITE_PX / 2;
                const bool head = cx * cx + (y - 13) * (y - 13) <= 100;
                const bool tail = y > 13 && y < 37 && abs(cx) * 23 <= (37 - y) * 9;
                inside = head || tail;
            } else {
                // Un Z : deux barres et une diagonale.
                const bool in_box = x >= 6 && x < 34 && y >= 6 && y < 34;
                inside = in_box && (y < 12 || y >= 28 || abs(x + y - (SPRITE_PX - 1)) <= 4);
            }
            if (inside) {
                uint8_t *px = data + (size_t)(y * SPRITE_PX + x) * 4;
                // Octets dans l'ordre bleu, vert, rouge.
                static const uint8_t color[][3] = { { 0x80, 0x50, 0xFF }, { 0xEA, 0xF1, 0xF4 }, { 0xFF, 0xCD, 0x6E } };
                px[0] = color[shape][0];
                px[1] = color[shape][1];
                px[2] = color[shape][2];
                px[3] = 0xFF;
            }
        }
    }
    memset(dsc, 0, sizeof(*dsc));
    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_ARGB8888;
    dsc->header.w = SPRITE_PX;
    dsc->header.h = SPRITE_PX;
    dsc->header.stride = SPRITE_PX * 4;
    dsc->data_size = (uint32_t)bytes;
    dsc->data = data;
    return true;
}

// Angle et distance de chaque pixel, calculés une fois : la spirale tourne sans trigonométrie.
static bool paint_spiral_map(void)
{
    s_spiral = heap_caps_malloc((size_t)EYE_PX * EYE_PX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_spiral == NULL) {
        return false;
    }
    const float center = (EYE_PX - 1) * 0.5f;
    for (int y = 0; y < EYE_PX; y++) {
        for (int x = 0; x < EYE_PX; x++) {
            const float dx = (float)x - center;
            const float dy = (float)y - center;
            const float turn = (atan2f(dy, dx) + 3.14159265f) * (256.0f / 6.2831853f);
            s_spiral[y * EYE_PX + x] = (uint8_t)(int)(turn + sqrtf(dx * dx + dy * dy) * 9.0f);
        }
    }
    return true;
}

static void compose_spiral(void)
{
    const float center = (EYE_PX - 1) * 0.5f;
    const float r2 = (center - 1.0f) * (center - 1.0f);
    const uint16_t skin = skin565();
    const uint16_t ink = s_festive ? rgb565(0xFF, 0xC8, 0x40) : rgb565(0x6E, 0xCD, 0xFF);
    const uint8_t turn = (uint8_t)(s_phase * 18);
    for (int y = 0; y < EYE_PX; y++) {
        const float dy = (float)y - center;
        for (int x = 0; x < EYE_PX; x++) {
            const float dx = (float)x - center;
            const bool lit = dx * dx + dy * dy <= r2 && (uint8_t)(s_spiral[y * EYE_PX + x] + turn) < 128;
            s_iris_shown[y * EYE_PX + x] = lit ? ink : skin;
        }
    }
    // Le souvenir du dernier dessin ne vaut plus : la sortie du vertige doit repeindre l'iris.
    s_eye_lid = -1;
    lv_obj_invalidate(s_eye_l);
    lv_obj_invalidate(s_eye_r);
}

static lv_obj_t *make_eye(lv_obj_t *parent)
{
    lv_obj_t *eye = lv_obj_create(parent);
    lv_obj_remove_style_all(eye);
    lv_obj_set_size(eye, EYE_PX, EYE_PX);
    // Le fond reprend la peau : l'iris est déjà peint en cercle, les coins du carré restent invisibles.
    lv_obj_set_style_bg_color(eye, lv_color_hex(s_skin), 0);
    lv_obj_set_style_bg_opa(eye, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(eye, 0, 0);
    // Le découpage rond de LVGL passe par un calque. En bas, ce calque laisse un rectangle
    // pendant le clignement, surtout sur l'œil droit.
    lv_obj_set_clickable(eye, false);
    lv_obj_set_scrollable(eye, false);

    lv_obj_t *iris = lv_image_create(eye);
    lv_image_set_src(iris, &s_iris_dsc);
    lv_obj_center(iris);
    lv_obj_set_clickable(iris, false);
    return eye;
}

static int16_t clamp_travel(int16_t value)
{
    if (value > PUPIL_TRAVEL) {
        return PUPIL_TRAVEL;
    }
    if (value < -PUPIL_TRAVEL) {
        return -PUPIL_TRAVEL;
    }
    return value;
}

static int16_t pupil_size(void)
{
    // Surprise et écoute ouvrent la pupille, comme sur un regard plus attentif.
    if (s_state == FACE_SURPRISED || s_state == FACE_LISTENING) {
        return 92;
    }
    if (s_state == FACE_ANGRY || s_state == FACE_SLEEPY) {
        return 70;
    }
    // Toutes petites pupilles : la peur quand la tête est en bas.
    if (s_state == FACE_UPSIDE) {
        return 44;
    }
    return 82;
}

static void stamp_disc(float cx, float cy, float radius, uint16_t color)
{
    const int x0 = (int)(cx - radius);
    const int y0 = (int)(cy - radius);
    const int x1 = (int)(cx + radius + 1.0f);
    const int y1 = (int)(cy + radius + 1.0f);
    const float r2 = radius * radius;
    for (int y = y0; y <= y1; y++) {
        if (y < 0 || y >= EYE_PX) {
            continue;
        }
        for (int x = x0; x <= x1; x++) {
            if (x < 0 || x >= EYE_PX) {
                continue;
            }
            const float dx = (float)x - cx;
            const float dy = (float)y - cy;
            if (dx * dx + dy * dy <= r2) {
                s_iris_shown[y * EYE_PX + x] = color;
            }
        }
    }
}

// Trois images : rond, ovale, puis un arc plus haut au milieu. Le masque garde l'iris sous cette forme.
static void mask_blink(int16_t lid, float center, float radius)
{
    const uint16_t skin = skin565();
    const float r2 = radius * radius;
    float open = radius;
    float toward_arc = 0.0f;
    if (lid <= 48) {
        // L'ovale de la deuxième image : environ la moitié de la hauteur, pupille encore visible.
        open = radius * (1.0f - 0.55f * ((float)lid / 48.0f));
    } else {
        toward_arc = (float)(lid - 48) / 52.0f;
        if (toward_arc > 1.0f) {
            toward_arc = 1.0f;
        }
        open = radius * 0.45f;
    }

    for (int y = 0; y < EYE_PX; y++) {
        const float dy = (float)y - center;
        for (int x = 0; x < EYE_PX; x++) {
            const float dx = (float)x - center;
            if (dx * dx + dy * dy > r2) {
                continue;
            }
            float norm = 1.0f - (dx * dx) / r2;
            if (norm < 0.0f) {
                norm = 0.0f;
            }
            const float span = sqrtf(norm);
            float top = -open * span;
            float bottom = open * span;
            if (toward_arc > 0.0f) {
                const float ax = dx / radius;
                // L'arc fermé est plus haut au centre et retombe sur les côtés, comme la troisième image.
                const float curve = -0.18f * radius + 0.46f * radius * ax * ax;
                float reach = 1.0f - (ax * ax) / (0.88f * 0.88f);
                if (reach < 0.0f) {
                    s_iris_shown[y * EYE_PX + x] = skin;
                    continue;
                }
                const float half = 12.0f * sqrtf(reach);
                const float arc_top = curve - half;
                const float arc_bottom = curve + half;
                top = top + (arc_top - top) * toward_arc;
                bottom = bottom + (arc_bottom - bottom) * toward_arc;
            }
            if (dy < top || dy > bottom) {
                s_iris_shown[y * EYE_PX + x] = skin;
            }
        }
    }
}

static void compose_eye(const face_pose_t *pose, int16_t cheek_pct)
{
    if (s_state == FACE_DIZZY) {
        compose_spiral();
        return;
    }
    // Endormi, l'œil prend la forme de l'arc fermé du clignement et y reste.
    const bool closed = s_state == FACE_SLEEPY;
    const int16_t gaze_x = clamp_travel(scaled(pose->gaze_x));
    const int16_t gaze_y = clamp_travel(scaled(pose->gaze_y));
    const int16_t pupil = pupil_size();
    int16_t lid = closed ? 100 : pose->lid;
    if (lid < 0) {
        lid = 0;
    }
    if (lid > 100) {
        lid = 100;
    }
    if (cheek_pct < 0) {
        cheek_pct = 0;
    }
    if (cheek_pct > 100) {
        cheek_pct = 100;
    }
    if (lid == s_eye_lid && cheek_pct == s_eye_cheek && gaze_x == s_eye_gaze_x && gaze_y == s_eye_gaze_y
        && pupil == s_eye_pupil) {
        return;
    }
    s_eye_lid = lid;
    s_eye_cheek = cheek_pct;
    s_eye_gaze_x = gaze_x;
    s_eye_gaze_y = gaze_y;
    s_eye_pupil = pupil;

    const size_t bytes = (size_t)EYE_PX * (size_t)EYE_PX * sizeof(uint16_t);
    memcpy(s_iris_shown, s_iris, bytes);

    const float center = (EYE_PX - 1) * 0.5f;
    const float radius = center - 1.0f;
    // Sur l'arc fermé, la pupille disparaît : il ne reste que la bande d'iris.
    if (!((s_blinking || closed) && lid > 58)) {
        stamp_disc(center + (float)gaze_x, center + (float)gaze_y, pupil * 0.5f, rgb565(0x0A, 0x0A, 0x0A));
        stamp_disc(center + (float)gaze_x + 14.0f, center + (float)gaze_y - 16.0f, 8.0f, rgb565(0xFF, 0xF8, 0xEE));
        stamp_disc(center + (float)gaze_x + 24.0f, center + (float)gaze_y - 4.0f, 3.5f, rgb565(0xFF, 0xF8, 0xEE));
    }

    if (s_blinking || closed) {
        mask_blink(lid, center, radius);
        lv_obj_invalidate(s_eye_l);
        lv_obj_invalidate(s_eye_r);
        return;
    }

    // À fond, plus aucune ligne : l'œil est fermé, de la couleur du visage.
    if (lid >= 98 && cheek_pct >= 98) {
        const uint16_t skin = skin565();
        for (int i = 0; i < EYE_PX * EYE_PX; i++) {
            s_iris_shown[i] = skin;
        }
    } else if (lid > 0 || cheek_pct > 0) {
        const uint16_t skin = skin565();
        const float open_top = radius * (float)(100 - lid) / 100.0f;
        const float open_bottom = radius * (float)(100 - cheek_pct) / 100.0f;
        const float r2 = radius * radius;
        // La courbe ne dépend que de la colonne : une racine par colonne suffit, pas par pixel.
        float span[EYE_PX];
        for (int x = 0; x < EYE_PX; x++) {
            const float dx = (float)x - center;
            const float norm = 1.0f - (dx * dx) / r2;
            span[x] = norm > 0.0f ? sqrtf(norm) : 0.0f;
        }
        for (int y = 0; y < EYE_PX; y++) {
            const float dy = (float)y - center;
            for (int x = 0; x < EYE_PX; x++) {
                const float dx = (float)x - center;
                if (dx * dx + dy * dy > r2) {
                    continue;
                }
                const float edge = (dy < 0.0f ? open_top : open_bottom) * span[x];
                if (fabsf(dy) > edge) {
                    s_iris_shown[y * EYE_PX + x] = skin;
                }
            }
        }
    }

    lv_obj_invalidate(s_eye_l);
    lv_obj_invalidate(s_eye_r);
}

static void apply_pose(const face_pose_t *pose)
{
    // LVGL redessine tout l'objet dès qu'un style est reposé, même avec la même valeur.
    // Sans ce souvenir, le disque de 412 px repartait à chaque image.
    static int16_t drawn_eye_y = 0x7FFF;
    static int16_t drawn_mouth = -1;
    static int16_t drawn_mouth_w = -1;
    static int16_t drawn_mouth_h = -1;
    static int16_t drawn_mouth_x = 0x7FFF;
    static int16_t drawn_mouth_y = 0x7FFF;
    static int16_t drawn_shift = 0x7FFF;

    // La respiration décale les yeux et la bouche. Bouger tout le disque
    // redessinait les 412 px à chaque image, et le visage tombait vers 9 images/s.
    const int16_t eye_y = (int16_t)(EYE_CENTER_Y + pose->bounce);
    if (eye_y != drawn_eye_y) {
        lv_obj_align(s_eye_l, LV_ALIGN_CENTER, -EYE_CENTER_X, eye_y);
        lv_obj_align(s_eye_r, LV_ALIGN_CENTER, EYE_CENTER_X, eye_y);
        drawn_eye_y = eye_y;
    }

    int16_t cheek = pose->cheek;
    if (s_blinking && pose->lid > cheek) {
        // Haut et bas se rapprochent ensemble : l'œil s'aplatit, puis disparaît.
        cheek = pose->lid;
    }
    compose_eye(pose, cheek);

    const int16_t mouth_w = scaled(pose->mouth_w);
    const int16_t mouth_h = scaled(pose->mouth_h);
    int16_t mouth_x = 0;
    int16_t mouth_y = (int16_t)(scaled(64) + pose->bounce);
    if (pose->mouth == MOUTH_SMILE || pose->mouth == MOUTH_FROWN) {
        mouth_x = scaled((int16_t)(pose->gaze_x / 3));
        mouth_y = (int16_t)(scaled(46) + pose->bounce);
    } else if (pose->mouth == MOUTH_O) {
        mouth_y = (int16_t)(scaled(62) + pose->bounce);
    } else {
        mouth_x = scaled((int16_t)(pose->gaze_x / 4));
    }

    if (pose->mouth != drawn_mouth || mouth_w != drawn_mouth_w || mouth_h != drawn_mouth_h ||
        mouth_x != drawn_mouth_x || mouth_y != drawn_mouth_y) {
        lv_obj_set_hidden(s_mouth_bar, pose->mouth == MOUTH_SMILE || pose->mouth == MOUTH_FROWN || pose->mouth == MOUTH_O);
        lv_obj_set_hidden(s_mouth_arc, !(pose->mouth == MOUTH_SMILE || pose->mouth == MOUTH_FROWN));
        lv_obj_set_hidden(s_mouth_o, pose->mouth != MOUTH_O);

        if (pose->mouth == MOUTH_SMILE || pose->mouth == MOUTH_FROWN) {
            lv_obj_set_size(s_mouth_arc, mouth_w, mouth_h);
            // Plus près des yeux, comme le petit sourire sous le visage du robot.
            lv_obj_align(s_mouth_arc, LV_ALIGN_CENTER, mouth_x, mouth_y);
            if (pose->mouth == MOUTH_SMILE) {
                lv_arc_set_angles(s_mouth_arc, 30, 150);
            } else {
                lv_arc_set_angles(s_mouth_arc, 200, 340);
            }
        } else if (pose->mouth == MOUTH_O) {
            lv_obj_set_size(s_mouth_o, mouth_w, mouth_h);
            lv_obj_align(s_mouth_o, LV_ALIGN_CENTER, 0, mouth_y);
        } else {
            lv_obj_set_size(s_mouth_bar, mouth_w, mouth_h);
            lv_obj_set_style_radius(s_mouth_bar, pose->mouth == MOUTH_OPEN ? scaled(10) : LV_RADIUS_CIRCLE, 0);
            lv_obj_align(s_mouth_bar, LV_ALIGN_CENTER, mouth_x, mouth_y);
        }
        drawn_mouth = pose->mouth;
        drawn_mouth_w = mouth_w;
        drawn_mouth_h = mouth_h;
        drawn_mouth_x = mouth_x;
        drawn_mouth_y = mouth_y;
    }

    // Une rotation du visage entier exige un calque d'environ 240 Ko. LVGL n'a que 64 Ko :
    // l'allocation échoue dès que l'inclinaison n'est plus nulle, et le visage disparaît.
    // Le décalage horizontal garde le basculement de l'émotion confuse sans ce calque.
    const int16_t shift = (int16_t)(pose->shake + pose->tilt);
    if (shift != drawn_shift) {
        lv_obj_set_style_translate_x(s_face, shift, 0);
        drawn_shift = shift;
    }
}

static void start_demo_chain(face_state_t state, int64_t now)
{
    face_set_state(state);
    if (state == FACE_LISTENING) {
        s_demo_next = FACE_THINKING;
        s_demo_until_us = now + 1400000;
    } else if (state == FACE_THINKING) {
        s_demo_next = FACE_SPEAKING;
        s_demo_until_us = now + 1500000;
    } else if (state == FACE_SPEAKING) {
        s_demo_next = FACE_HAPPY;
        s_demo_until_us = now + 2000000;
    } else if (state == FACE_HAPPY) {
        s_demo_next = FACE_IDLE;
        s_demo_until_us = now + 1600000;
    } else {
        s_demo_until_us = 0;
    }
}

static bool make_art(lv_image_dsc_t *dsc, int width, int height)
{
    const size_t bytes = (size_t)width * height * 4;
    uint8_t *data = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (data == NULL) {
        return false;
    }
    memset(dsc, 0, sizeof(*dsc));
    dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc->header.cf = LV_COLOR_FORMAT_ARGB8888;
    dsc->header.w = width;
    dsc->header.h = height;
    dsc->header.stride = width * 4;
    dsc->data_size = (uint32_t)bytes;
    dsc->data = data;
    return true;
}

// Bascule tout le visage d'un thème à l'autre.
static void apply_theme(bool festive)
{
    s_festive = festive;
    s_skin = festive ? FACE_SKIN_FESTIVE : FACE_SKIN;
    fill_iris();
    lv_obj_t *const painted[] = { lv_screen_active(), s_face, s_eye_l, s_eye_r, s_note_title, s_note_detail };
    for (size_t i = 0; i < sizeof(painted) / sizeof(painted[0]); i++) {
        lv_obj_set_style_bg_color(painted[i], lv_color_hex(s_skin), 0);
    }
    lv_obj_set_style_arc_color(s_mouth_arc, lv_color_hex(s_skin), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_wink_arc, lv_color_hex(festive ? WINK_COLOR_FESTIVE : WINK_COLOR),
                               LV_PART_INDICATOR);
    // Force le prochain dessin des yeux.
    s_eye_lid = -1;
}

static void place_spark(int i, int x, int y, int size, uint32_t color)
{
    lv_obj_set_size(s_sparks[i], size, size);
    lv_obj_set_style_bg_color(s_sparks[i], lv_color_hex(color), 0);
    lv_obj_align(s_sparks[i], LV_ALIGN_CENTER, x, y);
    lv_obj_set_hidden(s_sparks[i], false);
}

// Bonnet, flocons au repos et feux d'artifice du Nouvel An.
static void update_festive(int64_t now)
{
    static int64_t checked_us;
    static bool new_year;
    static bool shown;
    // La date ne change pas trente fois par seconde.
    if (now - checked_us >= 1000000) {
        checked_us = now;
        const bool festive = theme_active();
        if (festive != s_festive) {
            apply_theme(festive);
        }
        const bool party = theme_new_year();
        if (party && !new_year) {
            face_note_activity();
            sound_play(FACE_HAPPY);
        }
        new_year = party;
    }

    // Le volume et les rappels s'écrivent en haut : le bonnet leur laisse la place.
    lv_obj_set_hidden(s_hat, !s_festive || s_volume_until_us != 0 || !lv_obj_is_hidden(s_note_title));

    const bool calm = s_state == FACE_IDLE || s_state == FACE_HAPPY || s_state == FACE_SLEEPY;
    const bool fireworks = new_year && calm;
    const bool snow = s_festive && !fireworks && s_state == FACE_IDLE;
    lv_obj_set_hidden(s_year_label, !fireworks);
    if (!fireworks && !snow) {
        if (shown) {
            for (int i = 0; i < SPARKS; i++) {
                lv_obj_set_hidden(s_sparks[i], true);
            }
            shown = false;
        }
        return;
    }
    shown = true;

    if (fireworks) {
        // L'écran reste allumé pendant le spectacle.
        face_note_activity();
        static const int16_t cx[] = { -90, 100, -20 };
        static const int16_t cy[] = { -80, -30, 90 };
        static const uint32_t colors[] = { 0xFFD24A, 0x6ECDFF, 0x7CFF8A, 0xFF6A9A };
        const int ms = (int)(now / 1000);
        const int burst = ms / 1100;
        const int age = ms % 1100;
        for (int i = 0; i < SPARKS; i++) {
            const int angle = i * 360 / SPARKS;
            const int radius = 12 + age * 90 / 1100;
            const int x = cx[burst % 3] + lv_trigo_cos((int16_t)angle) * radius / 32767;
            // Les étincelles retombent en s'éteignant.
            const int y = cy[burst % 3] + lv_trigo_sin((int16_t)angle) * radius / 32767 + age * age / 40000;
            place_spark(i, x, y, age < 700 ? 9 : 5, colors[burst % 4]);
        }
        return;
    }
    for (int i = 0; i < SPARKS; i++) {
        if (i >= FLAKES) {
            lv_obj_set_hidden(s_sparks[i], true);
            continue;
        }
        // Chaque flocon a sa vitesse et sa colonne ; la position se déduit de l'heure.
        const int fall = (int)((now / (38000 + i * 3500) + i * 97) % 440);
        const int x = -165 + i * 37 + wave(s_phase + i * 23, 90, 12);
        place_spark(i, x, fall - 220, 5 + i % 3 * 2, 0xF4F1EA);
    }
}

static void update_life(int64_t now)
{
    if (s_pressed) {
        return;
    }

    const bool may_blink = s_state != FACE_ERROR && s_state != FACE_SLEEPY && s_state != FACE_DIZZY &&
                           s_state != FACE_YAWN && s_state != FACE_WINK;
    if (may_blink && now >= s_next_blink_us && s_blink_until_us == 0 && !s_blinking) {
        s_blink_started_us = now;
        s_blinking = true;
        schedule_blink(now);
    }

    if (s_state == FACE_IDLE || s_state == FACE_THINKING) {
        if (now >= s_next_glance_us) {
            s_target.gaze_x = (int16_t)((int)(esp_random() % 25) - 12);
            s_target.gaze_y = (int16_t)((int)(esp_random() % 11) - 5);
            if (s_state == FACE_THINKING) {
                s_target.gaze_x = (int16_t)(10 + (int)(esp_random() % 8));
                s_target.gaze_y = (int16_t)(-18 - (int)(esp_random() % 4));
            }
            s_glance_until_us = now + 700000;
            schedule_glance(now);
        } else if (s_glance_until_us != 0 && now >= s_glance_until_us) {
            const face_pose_t base = pose_for_state(s_state);
            s_target.gaze_x = base.gaze_x;
            s_target.gaze_y = base.gaze_y;
            s_glance_until_us = 0;
        }
    }
}

static void act_emotion(face_pose_t *wanted, int64_t now)
{
    const int64_t age_ms = (now - s_state_started_us) / 1000;

    // Respiration commune : le visage ne doit jamais rester une image fixe.
    wanted->bounce = wave(s_phase, 84, 2);

    if (s_state == FACE_IDLE) {
        wanted->bounce = wave(s_phase, 96, 3);
        wanted->eye_h = (int16_t)(wanted->eye_h + wave(s_phase, 96, 2));
    } else if (s_state == FACE_HAPPY) {
        wanted->bounce = (int16_t)(-2 + wave(s_phase, 16, 5));
        wanted->cheek = (int16_t)(48 + wave(s_phase, 16, 8));
        wanted->mouth_w = (int16_t)(78 + wave(s_phase, 16, 6));
        if (age_ms < 220) {
            wanted->bounce = -8;
            wanted->cheek = 64;
        }
    } else if (s_state == FACE_SAD) {
        wanted->bounce = (int16_t)(2 + wave(s_phase, 110, 2));
        wanted->lid = (int16_t)(30 + ((wave(s_phase, 110, 10) + 10) / 2));
        if (age_ms < 420) {
            wanted->lid = 48;
            wanted->gaze_y = 16;
        }
    } else if (s_state == FACE_SURPRISED) {
        wanted->eye_h = (int16_t)(wanted->eye_h + wave(s_phase, 22, 2));
        if (age_ms < 180) {
            wanted->eye_h = 92;
            wanted->eye_w = 52;
            wanted->brow_y = -24;
            wanted->mouth_w = 22;
            wanted->mouth_h = 22;
            wanted->bounce = -6;
        }
    } else if (s_state == FACE_ANGRY) {
        wanted->shake = wave(s_phase, 8, 2);
        wanted->brow_y = (int16_t)(10 + wave(s_phase, 28, 2));
        if (age_ms < 180) {
            wanted->brow_tilt = 32;
            wanted->brow_y = 16;
            wanted->lid = 36;
        }
    } else if (s_state == FACE_SLEEPY) {
        // Respiration lente, bouche qui s'entrouvre à chaque souffle.
        wanted->bounce = (int16_t)(3 + wave(s_phase, 120, 5));
        wanted->mouth = MOUTH_O;
        wanted->mouth_w = (int16_t)(12 + wave(s_phase, 120, 4));
        wanted->mouth_h = wanted->mouth_w;
    } else if (s_state == FACE_LOVE) {
        wanted->bounce = wave(s_phase, 24, 5);
        wanted->tilt = wave(s_phase, 48, 6);
    } else if (s_state == FACE_DIZZY) {
        wanted->shake = wave(s_phase, 22, 16);
        wanted->bounce = wave(s_phase, 14, 5);
    } else if (s_state == FACE_SULK) {
        wanted->bounce = wave(s_phase, 110, 2);
    } else if (s_state == FACE_UPSIDE) {
        // Pupilles qui tremblent et visage agité : la panique doit se voir de loin.
        wanted->gaze_x = (s_phase / 3) % 2 ? 6 : -6;
        wanted->shake = wave(s_phase, 7, 7);
        wanted->tilt = wave(s_phase, 60, 10);
        wanted->bounce = wave(s_phase, 30, 4);
    } else if (s_state == FACE_YAWN) {
        // La bouche s'ouvre en grand puis se referme, les yeux se plissent au sommet.
        const int open = age_ms < 700 ? (int)(age_ms * 40 / 700) : (int)(age_ms < 1400 ? (1400 - age_ms) * 40 / 700 : 0);
        wanted->mouth_w = (int16_t)(20 + open);
        wanted->mouth_h = (int16_t)(20 + open);
        wanted->lid = (int16_t)(40 + open);
        wanted->bounce = (int16_t)(-open / 8);
    } else if (s_state == FACE_WINK) {
        wanted->bounce = wave(s_phase, 20, 3);
        wanted->tilt = 6;
    } else if (s_state == FACE_CONFUSED) {
        const bool left = ((s_phase / 28) % 2) == 0;
        // Un balancement plus court laisse voir le regard qui suit l'inclinaison.
        wanted->gaze_x = left ? 8 : -6;
        wanted->brow_split = left ? 18 : 6;
        wanted->tilt = left ? 7 : -5;
        wanted->bounce = wave(s_phase, 36, 2);
    } else if (s_state == FACE_LISTENING) {
        wanted->eye_h = (int16_t)(72 + wave(s_phase, 18, 5));
        wanted->brow_y = (int16_t)(-8 - wave(s_phase, 18, 3));
        wanted->mouth_h = (int16_t)(12 + wave(s_phase, 18, 3));
    } else if (s_state == FACE_THINKING) {
        wanted->brow_split = (int16_t)(10 + wave(s_phase, 40, 4));
        wanted->bounce = wave(s_phase, 64, 2);
    } else if (s_state == FACE_SPEAKING) {
        // Pendant une vraie réponse, la bouche suit le volume lu. La démo garde les syllabes.
        const uint8_t syllable = s_speech_level > 0
            ? (uint8_t)(4 + (s_speech_level / 6))
            : k_talk[(s_phase / 2) % (sizeof(k_talk) / sizeof(k_talk[0]))];
        wanted->mouth_h = (int16_t)(8 + syllable);
        wanted->mouth_w = (int16_t)(22 + syllable);
        wanted->bounce = (int16_t)((syllable > 12) ? -2 : 1);
        wanted->eye_h = (int16_t)(56 + syllable / 4);
    } else if (s_state == FACE_ERROR) {
        if (age_ms < 720) {
            const int16_t amp = (int16_t)(9 - age_ms / 90);
            wanted->shake = (s_phase % 2) ? amp : (int16_t)(-amp);
        }
        wanted->lid = (int16_t)(26 + wave(s_phase, 14, 4));
    }

    // Pendant le réglage le visage est confus, pas au repos. Le regard doit quand même suivre la carte.
    if (s_state != FACE_LISTENING && s_state != FACE_THINKING && s_state != FACE_SPEAKING && s_state != FACE_ERROR &&
        s_state < FACE_LOVE) {
        wanted->gaze_x = (int16_t)(wanted->gaze_x + s_look_x);
        wanted->gaze_y = (int16_t)(wanted->gaze_y + s_look_y);
    }
}

// Un toucher sur un œil le fait cligner seul.
static bool wink_touched_eye(void)
{
    const int dy = s_press_point.y - (FACE_SIZE / 2 + EYE_CENTER_Y);
    for (int side = -1; side <= 1; side += 2) {
        const int dx = s_press_point.x - (FACE_SIZE / 2 + side * EYE_CENTER_X);
        if (dx * dx + dy * dy <= (EYE_PX / 2) * (EYE_PX / 2)) {
            s_wink_left = side < 0;
            return face_react(FACE_WINK, 900);
        }
    }
    return false;
}

static void finish_release(int64_t now)
{
    const bool was_hold = s_hold_latched;
    const bool was_swipe = s_swiping;
    s_swiping = false;
    s_pressed = false;
    s_hold_latched = false;
    s_release_pending = false;

    if (was_hold) {
        if (s_talk != NULL) {
            s_talk(false);
        }
        // Sans réseau ni clé, le maintien garde la démonstration locale du visage.
        if (s_talk == NULL || !voice_can_talk()) {
            start_demo_chain(FACE_THINKING, now);
        }
        return;
    }

    const bool was_stroke = s_stroking;
    s_stroking = false;
    if (was_swipe || was_stroke) {
        return;
    }
    // Un toucher bref coupe la réponse ; sans réponse en cours, c'est un clin d'œil.
    if (voice_interrupt()) {
        face_set_state(FACE_IDLE);
        return;
    }

    if (wink_touched_eye()) {
        return;
    }
    if (s_state != FACE_SLEEPY) {
        s_blink_started_us = now;
        s_blinking = true;
    }
}

static void show_volume(int volume)
{
    lv_arc_set_value(s_volume_arc, volume);
    lv_label_set_text_fmt(s_volume_label, "Volume %d %%", volume);
    lv_obj_set_hidden(s_volume_arc, false);
    lv_obj_set_hidden(s_volume_label, false);
    char ip[16];
    const bool has_ip = net_get_ip(ip, sizeof(ip));
    const char *code = net_get_code();
    char version[32];
    const bool update = release_available(version, sizeof(version));
    lv_label_set_text_fmt(s_ip_label, "%s%s%s%s%s%s%s", has_ip ? "IP " : "", has_ip ? ip : "Hors ligne",
                          code ? "\nCode " : "", code ? code : "", wake_enabled() ? "" : "\nHey Nova coupé",
                          update ? "\nMise à jour " : "", update ? version : "");
    lv_obj_set_hidden(s_ip_label, false);
    // Assez long pour recopier l'adresse et le code.
    s_volume_until_us = esp_timer_get_time() + 5000000;
}

static void track_swipe(void)
{
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL || !s_pressed || s_hold_latched || s_stroking) {
        return;
    }
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    const int32_t dx = point.x - s_press_point.x;
    const int32_t dy = point.y - s_press_point.y;
    if (!s_swiping) {
        if (LV_ABS(dy) < SWIPE_START_PX || LV_ABS(dy) <= LV_ABS(dx)) {
            return;
        }
        s_swiping = true;
        s_swipe_anchor_y = s_press_point.y;
        show_volume(audio_get_volume());
    }
    // Vers le haut, les ordonnées diminuent : le volume monte.
    const int steps = (int)((s_swipe_anchor_y - point.y) / SWIPE_STEP_PX);
    if (steps != 0) {
        s_swipe_anchor_y -= steps * SWIPE_STEP_PX;
        audio_set_volume(audio_get_volume() + steps * VOLUME_STEP);
    }
    show_volume(audio_get_volume());
}

// La caresse se fait à l'horizontale : le vertical règle déjà le volume.
static void track_caress(void)
{
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL || !s_pressed || s_hold_latched || s_swiping) {
        return;
    }
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    const int32_t dx = point.x - s_press_point.x;
    const int32_t dy = point.y - s_press_point.y;
    if (!s_stroking && LV_ABS(dx) >= SWIPE_START_PX && LV_ABS(dx) > LV_ABS(dy)) {
        s_stroking = true;
    }
    if (caress_feed(&s_caress, (int)point.x)) {
        // Prolonger sans changer d'état évite que les cœurs repartent de zéro à chaque aller.
        if (s_state == FACE_LOVE) {
            s_react_until_us = esp_timer_get_time() + LOVE_MS * 1000LL;
        } else {
            face_react(FACE_LOVE, LOVE_MS);
        }
    }
}

// Cœurs pendant la caresse, « z » pendant le sommeil, gouttes de sueur quand la tête est en bas.
static void update_particles(int64_t now)
{
    static bool shown;
    const bool love = s_state == FACE_LOVE;
    const bool asleep = s_state == FACE_SLEEPY;
    const bool inverted = s_state == FACE_UPSIDE;
    if (!love && !asleep && !inverted) {
        if (shown) {
            for (int i = 0; i < PARTICLES; i++) {
                lv_obj_set_hidden(s_particles[i], true);
            }
            shown = false;
        }
        return;
    }
    shown = true;

    static const int16_t heart_x[PARTICLES] = { -130, 95, -45, 135, 10 };
    static const int16_t drop_x[PARTICLES] = { -160, 160, -105, 115, 0 };
    const int count = asleep ? 3 : PARTICLES;
    const int period = love ? 1500 : (inverted ? 900 : 2700);
    const int age = (int)((now - s_state_started_us) / 1000);
    for (int i = 0; i < PARTICLES; i++) {
        const int since = age - i * period / count;
        const bool visible = i < count && since >= 0;
        lv_obj_set_hidden(s_particles[i], !visible);
        if (!visible) {
            continue;
        }
        const int step = since % period;
        int x;
        int y;
        if (love) {
            lv_image_set_src(s_particles[i], s_festive ? &s_star_dsc : &s_heart_dsc);
            x = heart_x[i] + wave(s_phase + i * 9, 30, 10);
            y = 70 - 210 * step / period;
        } else if (inverted) {
            lv_image_set_src(s_particles[i], &s_drop_dsc);
            // Vers le haut de l'écran : c'est le sol quand la carte est retournée.
            x = drop_x[i];
            y = -20 - 140 * step / period;
        } else {
            lv_image_set_src(s_particles[i], &s_zed_dsc);
            x = 55 + 60 * step / period;
            y = -90 - 75 * step / period;
        }
        lv_obj_align(s_particles[i], LV_ALIGN_CENTER, x, y);
        lv_obj_set_style_image_opa(s_particles[i], (lv_opa_t)(255 - 255 * step / period), 0);
    }
}

static void face_tick(lv_timer_t *timer)
{
    (void)timer;
    const int64_t now = esp_timer_get_time();
    s_phase++;

    // Le SPD2010 saute parfois une trame pendant que le doigt est encore posé.
    // Sans ce délai, LVGL voit un relâchement, le maintien n'atteint jamais 380 ms,
    // et chaque saut referme les yeux comme un appui court.
    if (s_release_pending && (now - s_release_us) > 120000) {
        finish_release(now);
    }

    if (s_pressed && !s_release_pending && !s_hold_latched && !s_swiping && !s_stroking && (now - s_press_started_us) > 380000) {
        s_hold_latched = true;
        s_demo_until_us = 0;
        face_set_state(FACE_LISTENING);
        if (s_talk != NULL) {
            s_talk(true);
        }
    }

    if (s_demo_until_us != 0 && now >= s_demo_until_us) {
        const face_state_t next = s_demo_next;
        s_demo_until_us = 0;
        start_demo_chain(next, now);
    }

    if (s_volume_until_us != 0 && now >= s_volume_until_us) {
        s_volume_until_us = 0;
        lv_obj_set_hidden(s_volume_arc, true);
        lv_obj_set_hidden(s_volume_label, true);
        lv_obj_set_hidden(s_ip_label, true);
    }

    // Au repos seulement : pendant une conversation ou un réglage, elle distrairait.
    char version[32];
    const bool dot = (s_state == FACE_IDLE || s_state == FACE_SLEEPY) && s_volume_until_us == 0 &&
                     release_available(version, sizeof(version));
    lv_obj_set_hidden(s_update_dot, !dot);

    if (s_react_until_us != 0 && now >= s_react_until_us) {
        face_set_state(FACE_IDLE);
    }
    update_life(now);
    update_particles(now);
    update_festive(now);

    face_pose_t wanted = s_target;
    act_emotion(&wanted, now);

    if (s_blinking) {
        // Ouvert, ovale, arc tenu, puis le chemin inverse. Chaque image reste assez longtemps pour se lire.
        const int64_t age = now - s_blink_started_us;
        const int64_t to_oval = 80000;
        const int64_t to_arc = 80000;
        const int64_t hold = (s_state == FACE_SLEEPY) ? 240000 : 110000;
        const int64_t reopen = 140000;
        const int64_t closed_at = to_oval + to_arc + hold;
        if (age < to_oval) {
            wanted.lid = (int16_t)(48 * age / to_oval);
        } else if (age < to_oval + to_arc) {
            wanted.lid = (int16_t)(48 + 52 * (age - to_oval) / to_arc);
        } else if (age < closed_at) {
            wanted.lid = 100;
        } else if (age < closed_at + reopen) {
            const int64_t back = age - closed_at;
            wanted.lid = (int16_t)(100 - (100 - s_target.lid) * back / reopen);
        } else {
            s_blinking = false;
            s_blink_until_us = 0;
        }
    }

    s_pose.eye_w = ease_toward(s_pose.eye_w, wanted.eye_w, 4);
    s_pose.eye_h = ease_toward(s_pose.eye_h, wanted.eye_h, 4);
    // Le regard doit rattraper l'inclinaison sans traîner derrière le geste.
    s_pose.gaze_x = ease_toward(s_pose.gaze_x, wanted.gaze_x, 3);
    s_pose.gaze_y = ease_toward(s_pose.gaze_y, wanted.gaze_y, 3);
    // Pendant le clignement, la paupière suit les trois images sans être lissée.
    s_pose.lid = s_blinking ? wanted.lid : ease_toward(s_pose.lid, wanted.lid, 2);
    s_pose.cheek = ease_toward(s_pose.cheek, wanted.cheek, 3);
    s_pose.brow_y = ease_toward(s_pose.brow_y, wanted.brow_y, 3);
    s_pose.brow_tilt = ease_toward(s_pose.brow_tilt, wanted.brow_tilt, 3);
    s_pose.brow_split = ease_toward(s_pose.brow_split, wanted.brow_split, 3);
    s_pose.mouth_w = ease_toward(s_pose.mouth_w, wanted.mouth_w, 3);
    s_pose.mouth_h = ease_toward(s_pose.mouth_h, wanted.mouth_h, 3);
    s_pose.bounce = ease_toward(s_pose.bounce, wanted.bounce, 3);
    s_pose.shake = wanted.shake;
    s_pose.tilt = ease_toward(s_pose.tilt, wanted.tilt, 4);
    s_pose.mouth = wanted.mouth;
    apply_pose(&s_pose);
}

static void on_screen_event(lv_event_t *event)
{
    const lv_event_code_t code = lv_event_get_code(event);
    const int64_t now = esp_timer_get_time();

    // Un toucher arrête la sonnerie, et ne fait rien d'autre jusqu'au relâchement.
    static bool swallow;
    if (swallow) {
        if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
            swallow = false;
        }
        return;
    }
    if (code == LV_EVENT_PRESSED && reminder_ringing()) {
        reminder_stop();
        s_last_activity_us = now;
        swallow = true;
        return;
    }

    if (code == LV_EVENT_PRESSED) {
        s_last_activity_us = now;
        // Un nouveau contact avant la fin du délai prolonge le même appui.
        if (s_release_pending) {
            s_release_pending = false;
            return;
        }
        s_pressed = true;
        s_hold_latched = false;
        s_press_started_us = now;
        s_swiping = false;
        lv_indev_t *indev = lv_indev_active();
        if (indev != NULL) {
            lv_indev_get_point(indev, &s_press_point);
        }
        s_stroking = false;
        caress_reset(&s_caress, (int)s_press_point.x);
        return;
    }

    if (code == LV_EVENT_PRESSING) {
        s_last_activity_us = now;
        track_caress();
        track_swipe();
        return;
    }

    if (code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) {
        return;
    }

    s_release_pending = true;
    s_release_us = now;
}

void face_set_state(face_state_t state)
{
    s_demo_until_us = 0;
    s_react_until_us = 0;
    s_state = state;
    s_target = pose_for_state(state);
    s_state_started_us = esp_timer_get_time();
    s_blink_until_us = 0;
    s_blinking = false;
    s_glance_until_us = 0;
    // Le clin d'œil remplace l'œil touché par un arc : les deux yeux partagent la même image.
    if (s_wink_arc != NULL) {
        lv_obj_set_hidden(s_eye_l, state == FACE_WINK && s_wink_left);
        lv_obj_set_hidden(s_eye_r, state == FACE_WINK && !s_wink_left);
        lv_obj_align(s_wink_arc, LV_ALIGN_CENTER, s_wink_left ? -EYE_CENTER_X : EYE_CENTER_X, EYE_CENTER_Y + 20);
        lv_obj_set_hidden(s_wink_arc, state != FACE_WINK);
    }
    for (int i = 0; i < 2; i++) {
        if (s_brows[i] != NULL) {
            lv_obj_set_hidden(s_brows[i], state != FACE_ANGRY);
        }
    }
    // Les spirales n'ont pas de chemin de retour : on force le prochain dessin de l'iris.
    s_eye_lid = -1;
    if (state == FACE_IDLE || state == FACE_SLEEPY) {
        s_speech_level = 0;
    }
    ESP_LOGI(TAG, "état %d", (int)state);
}

bool face_react(face_state_t state, int duration_ms)
{
    if (s_state == FACE_LISTENING || s_state == FACE_THINKING || s_state == FACE_SPEAKING || s_state == FACE_ERROR) {
        return false;
    }
    face_set_state(state);
    sound_play(state);
    if (duration_ms > 0) {
        s_react_until_us = esp_timer_get_time() + (int64_t)duration_ms * 1000;
    }
    face_note_activity();
    return true;
}

face_state_t face_get_state(void)
{
    return s_state;
}

void face_set_talk_handler(face_talk_cb_t handler)
{
    s_talk = handler;
}

void face_set_look(int16_t x, int16_t y)
{
    s_look_x = x;
    s_look_y = y;
}

void face_note_activity(void)
{
    s_last_activity_us = esp_timer_get_time();
}

int64_t face_last_activity_us(void)
{
    return s_last_activity_us;
}

void face_set_banner(const char *title, const char *detail)
{
    if (s_banner_title == NULL || s_setup_info) {
        return;
    }
    if (title == NULL || title[0] == '\0') {
        lv_obj_set_hidden(s_banner_title, true);
        lv_obj_set_hidden(s_banner_detail, true);
        return;
    }
    lv_label_set_text(s_banner_title, title);
    lv_label_set_text(s_banner_detail, detail ? detail : "");
    lv_obj_set_hidden(s_banner_title, false);
    lv_obj_set_hidden(s_banner_detail, false);
}

void face_set_note(const char *title, const char *detail)
{
    if (s_note_title == NULL) {
        return;
    }
    lv_obj_set_hidden(s_note_title, title == NULL);
    lv_obj_set_hidden(s_note_detail, title == NULL);
    if (title != NULL) {
        lv_label_set_text(s_note_title, title);
        lv_label_set_text(s_note_detail, detail ? detail : "");
        lv_obj_move_foreground(s_note_title);
        lv_obj_move_foreground(s_note_detail);
    }
}

void face_set_setup_info(const char *title, const char *detail)
{
    s_setup_info = false;
    face_set_banner(title, detail);
    s_setup_info = title != NULL;
}

void face_set_caption(const char *text)
{
    // La transcription ne s'affiche plus sous le visage.
    (void)text;
}

void face_set_speech_level(uint8_t level)
{
    s_speech_level = level > 100 ? 100 : level;
}

void face_set_clock(const char *hhmm)
{
    // L'heure reste dans l'horloge de la carte, sans ligne sous le visage.
    (void)hhmm;
}

void face_create(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(s_skin), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_clickable(screen, true);
    lv_obj_add_event_cb(screen, on_screen_event, LV_EVENT_ALL, NULL);

    s_face = lv_obj_create(screen);
    lv_obj_remove_style_all(s_face);
    lv_obj_set_size(s_face, FACE_SIZE, FACE_SIZE);
    lv_obj_center(s_face);
    lv_obj_set_style_bg_color(s_face, lv_color_hex(s_skin), 0);
    lv_obj_set_style_bg_opa(s_face, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_face, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_transform_pivot_x(s_face, FACE_SIZE / 2, 0);
    lv_obj_set_style_transform_pivot_y(s_face, FACE_SIZE / 2, 0);
    lv_obj_set_clickable(s_face, false);
    lv_obj_set_scrollable(s_face, false);

    if (!paint_iris()) {
        return;
    }

    s_eye_l = make_eye(s_face);
    s_eye_r = make_eye(s_face);
    if (!paint_spiral_map() || !paint_sprite(&s_heart_dsc, SPRITE_HEART) || !paint_sprite(&s_zed_dsc, SPRITE_ZED) ||
        !paint_sprite(&s_drop_dsc, SPRITE_DROP)) {
        ESP_LOGE(TAG, "animations impossibles");
        return;
    }

    s_wink_arc = lv_arc_create(s_face);
    lv_obj_remove_style(s_wink_arc, NULL, LV_PART_KNOB);
    lv_obj_set_size(s_wink_arc, 130, 130);
    lv_obj_set_style_arc_width(s_wink_arc, 22, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(s_wink_arc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_wink_arc, lv_color_hex(WINK_COLOR), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_wink_arc, true, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(s_wink_arc, 0, 0);
    lv_arc_set_angles(s_wink_arc, 200, 340);
    lv_obj_set_clickable(s_wink_arc, false);
    lv_obj_align(s_wink_arc, LV_ALIGN_CENTER, EYE_CENTER_X, EYE_CENTER_Y + 20);
    lv_obj_set_hidden(s_wink_arc, true);

    // Sourcils obliques, visibles seulement en colère : sans eux, elle ressemblait au repos.
    static const lv_point_precise_t brow_left[] = { { 0, 0 }, { BROW_W, BROW_H } };
    static const lv_point_precise_t brow_right[] = { { 0, BROW_H }, { BROW_W, 0 } };
    for (int i = 0; i < 2; i++) {
        s_brows[i] = lv_line_create(s_face);
        lv_line_set_points(s_brows[i], i == 0 ? brow_left : brow_right, 2);
        lv_obj_set_style_line_width(s_brows[i], 18, 0);
        lv_obj_set_style_line_rounded(s_brows[i], true, 0);
        lv_obj_set_style_line_color(s_brows[i], lv_color_hex(FACE_INK), 0);
        lv_obj_align(s_brows[i], LV_ALIGN_CENTER, i == 0 ? -EYE_CENTER_X : EYE_CENTER_X, EYE_CENTER_Y - 68);
        lv_obj_set_hidden(s_brows[i], true);
    }

    s_mouth_bar = lv_obj_create(s_face);
    lv_obj_remove_style_all(s_mouth_bar);
    lv_obj_set_style_bg_color(s_mouth_bar, lv_color_hex(FACE_INK), 0);
    lv_obj_set_style_bg_opa(s_mouth_bar, LV_OPA_COVER, 0);
    lv_obj_set_clickable(s_mouth_bar, false);

    s_mouth_arc = lv_arc_create(s_face);
    lv_obj_remove_style(s_mouth_arc, NULL, LV_PART_KNOB);
    // Bandeau épais : un trait fin disparaissait sous les grands yeux.
    lv_obj_set_style_arc_width(s_mouth_arc, 18, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_mouth_arc, 18, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_mouth_arc, lv_color_hex(s_skin), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_mouth_arc, lv_color_hex(FACE_INK), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_mouth_arc, true, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(s_mouth_arc, 0, 0);
    lv_obj_set_clickable(s_mouth_arc, false);

    s_mouth_o = lv_obj_create(s_face);
    lv_obj_remove_style_all(s_mouth_o);
    lv_obj_set_style_bg_opa(s_mouth_o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(s_mouth_o, lv_color_hex(FACE_INK), 0);
    lv_obj_set_style_border_width(s_mouth_o, scaled(6), 0);
    lv_obj_set_style_radius(s_mouth_o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_clickable(s_mouth_o, false);

    // Le texte de réglage reste sur le visage : le bord de l'écran rond coupe les coins.
    s_banner_title = lv_label_create(s_face);
    s_banner_detail = lv_label_create(s_face);
    lv_obj_set_style_text_font(s_banner_title, &font_fr_16, 0);
    lv_obj_set_style_text_font(s_banner_detail, &font_fr_16, 0);
    lv_obj_set_style_text_color(s_banner_title, lv_color_hex(FACE_INK), 0);
    lv_obj_set_style_text_color(s_banner_detail, lv_color_hex(FACE_INK), 0);
    lv_obj_set_style_text_align(s_banner_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_align(s_banner_detail, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_banner_title, 280);
    lv_obj_set_width(s_banner_detail, 300);
    lv_label_set_long_mode(s_banner_title, LV_LABEL_LONG_WRAP);
    lv_label_set_long_mode(s_banner_detail, LV_LABEL_LONG_WRAP);
    // Positions fixes : un visage plus grand ne doit pas pousser le texte hors du cercle.
    lv_obj_align(s_banner_title, LV_ALIGN_CENTER, 0, 138);
    lv_obj_align(s_banner_detail, LV_ALIGN_CENTER, 0, 160);
    lv_obj_set_clickable(s_banner_title, false);
    lv_obj_set_clickable(s_banner_detail, false);
    lv_obj_set_hidden(s_banner_title, true);
    lv_obj_set_hidden(s_banner_detail, true);

    // En haut : un rappel de trois lignes y tient sans être coupé par le bord rond.
    s_note_title = lv_label_create(screen);
    s_note_detail = lv_label_create(screen);
    lv_obj_t *const notes[] = { s_note_title, s_note_detail };
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_text_font(notes[i], &font_fr_16, 0);
        lv_obj_set_style_text_color(notes[i], lv_color_hex(FACE_INK), 0);
        lv_obj_set_style_text_align(notes[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_bg_color(notes[i], lv_color_hex(s_skin), 0);
        lv_obj_set_style_bg_opa(notes[i], LV_OPA_COVER, 0);
        lv_obj_set_clickable(notes[i], false);
        lv_obj_set_hidden(notes[i], true);
    }
    lv_obj_set_width(s_note_detail, 270);
    lv_obj_align(s_note_title, LV_ALIGN_TOP_MID, 0, 32);
    lv_obj_align(s_note_detail, LV_ALIGN_TOP_MID, 0, 56);

    for (int i = 0; i < PARTICLES; i++) {
        s_particles[i] = lv_image_create(s_face);
        lv_image_set_src(s_particles[i], &s_heart_dsc);
        lv_obj_set_clickable(s_particles[i], false);
        lv_obj_set_hidden(s_particles[i], true);
    }

    // Jauge sur le pourtour de l'écran rond, visible seulement pendant le réglage.
    s_volume_arc = lv_arc_create(screen);
    lv_obj_remove_style(s_volume_arc, NULL, LV_PART_KNOB);
    lv_obj_set_size(s_volume_arc, FACE_SIZE - 12, FACE_SIZE - 12);
    lv_obj_center(s_volume_arc);
    lv_arc_set_rotation(s_volume_arc, 135);
    lv_arc_set_bg_angles(s_volume_arc, 0, 270);
    lv_arc_set_range(s_volume_arc, 0, 100);
    lv_obj_set_style_arc_width(s_volume_arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_volume_arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_volume_arc, lv_color_hex(0x444444), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_volume_arc, lv_color_hex(FACE_INK), LV_PART_INDICATOR);
    lv_obj_set_clickable(s_volume_arc, false);
    lv_obj_set_hidden(s_volume_arc, true);
    s_volume_label = lv_label_create(screen);
    lv_obj_set_style_text_font(s_volume_label, &font_fr_16, 0);
    lv_obj_set_style_text_color(s_volume_label, lv_color_hex(FACE_INK), 0);
    lv_obj_align(s_volume_label, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_set_hidden(s_volume_label, true);
    s_ip_label = lv_label_create(screen);
    lv_obj_set_style_text_font(s_ip_label, &font_fr_16, 0);
    lv_obj_set_style_text_color(s_ip_label, lv_color_hex(FACE_INK), 0);
    lv_obj_set_style_text_align(s_ip_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ip_label, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_hidden(s_ip_label, true);

    // Thème de fête : créé une fois, masqué hors période.
    if (!make_art(&s_hat_dsc, ART_HAT_W, ART_HAT_H) || !make_art(&s_star_dsc, SPRITE_PX, SPRITE_PX)) {
        ESP_LOGE(TAG, "thème de fête impossible");
        return;
    }
    art_paint_hat((uint8_t *)s_hat_dsc.data);
    art_paint_star((uint8_t *)s_star_dsc.data, SPRITE_PX);
    for (int i = 0; i < SPARKS; i++) {
        s_sparks[i] = lv_obj_create(s_face);
        lv_obj_remove_style_all(s_sparks[i]);
        lv_obj_set_style_bg_opa(s_sparks[i], LV_OPA_COVER, 0);
        lv_obj_set_style_radius(s_sparks[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_clickable(s_sparks[i], false);
        lv_obj_set_hidden(s_sparks[i], true);
    }
    s_hat = lv_image_create(s_face);
    lv_image_set_src(s_hat, &s_hat_dsc);
    lv_obj_align(s_hat, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_clickable(s_hat, false);
    lv_obj_set_hidden(s_hat, true);
    s_year_label = lv_label_create(s_face);
    lv_obj_set_style_text_font(s_year_label, &font_fr_16, 0);
    lv_obj_set_style_text_color(s_year_label, lv_color_hex(WINK_COLOR_FESTIVE), 0);
    lv_label_set_text(s_year_label, "Bonne année !");
    lv_obj_align(s_year_label, LV_ALIGN_CENTER, 0, 150);
    lv_obj_set_hidden(s_year_label, true);

    // Tout en haut, au-dessus de la zone des rappels.
    s_update_dot = lv_obj_create(screen);
    lv_obj_remove_style_all(s_update_dot);
    lv_obj_set_size(s_update_dot, 14, 14);
    lv_obj_set_style_radius(s_update_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_update_dot, lv_color_hex(0xFFD166), 0);
    lv_obj_set_style_bg_opa(s_update_dot, LV_OPA_COVER, 0);
    lv_obj_align(s_update_dot, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_set_clickable(s_update_dot, false);
    lv_obj_set_hidden(s_update_dot, true);

    s_pose = pose_for_state(FACE_IDLE);
    s_target = s_pose;
    apply_pose(&s_pose);

    const int64_t now = esp_timer_get_time();
    s_state_started_us = now;
    s_last_activity_us = now;
    schedule_blink(now);
    schedule_glance(now);
    lv_timer_create(face_tick, 33, NULL);
    ESP_LOGI(TAG, "visage prêt");
}
