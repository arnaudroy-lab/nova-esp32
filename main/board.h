#pragma once

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "lvgl.h"

esp_err_t board_init(void);
lv_display_t *board_display(void);
i2c_master_bus_handle_t board_i2c_bus(void);
void board_set_backlight(uint8_t percent);
float board_battery_volts(void);
void board_power_off(void);
// Garde l'alimentation pendant un redémarrage logiciel, sur batterie aussi.
void board_hold_power(void);
void board_restart(void);
// Images complètes envoyées à l'écran depuis le dernier appel.
uint32_t board_take_frames(void);
