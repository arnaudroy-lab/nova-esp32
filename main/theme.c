#include "theme.h"

#include <time.h>

#include "settings.h"
#include "sound.h"

// Lu par plusieurs tâches ; écrit seulement depuis la page web.
static volatile festive_mode_t s_mode = FESTIVE_AUTO;

static struct tm local_now(void)
{
    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    return local;
}

void theme_init(void)
{
    s_mode = (festive_mode_t)settings_load_theme(FESTIVE_AUTO);
}

festive_mode_t theme_mode(void)
{
    return s_mode;
}

esp_err_t theme_set_mode(festive_mode_t mode)
{
    const esp_err_t err = settings_save_theme((uint8_t)mode);
    if (err == ESP_OK) {
        s_mode = mode;
    }
    return err;
}

bool theme_active(void)
{
    const struct tm local = local_now();
    const bool active = festive_active(s_mode, local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    // Le carillon remplace le son de la joie tant que le thème est là.
    sound_set_festive(active);
    return active;
}

bool theme_new_year(void)
{
    const struct tm local = local_now();
    return festive_new_year(s_mode, local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
                            local.tm_min);
}
