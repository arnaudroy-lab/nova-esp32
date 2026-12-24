#include "board.h"

#include "board_config.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_io_expander_tca9554.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_spd2010.h"
#include "esp_lcd_touch_spd2010.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "board";

static i2c_master_bus_handle_t s_i2c_bus;
static esp_io_expander_handle_t s_expander;
static esp_lcd_panel_io_handle_t s_panel_io;
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_touch_handle_t s_touch;
static lv_display_t *s_display;
// Bande DMA interne : le QSPI ne lit pas la PSRAM assez vite, et la copie
// automatique du pilote SPI réclame un bloc interne trop grand pour la voix.
#define LCD_BOUNCE_LINES 8
static uint8_t *s_lcd_bounce;
static size_t s_lcd_bounce_bytes;
static SemaphoreHandle_t s_lcd_flush_done;
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_adc_cali;
static bool s_adc_calibrated;
static volatile uint32_t s_frames;

uint32_t board_take_frames(void)
{
    const uint32_t frames = s_frames;
    s_frames = 0;
    return frames;
}

lv_display_t *board_display(void)
{
    return s_display;
}

i2c_master_bus_handle_t board_i2c_bus(void)
{
    return s_i2c_bus;
}

static void power_hold(void)
{
    // Sans ce niveau haut, la carte s'éteint dès que le bouton PWR est relâché sur batterie.
    gpio_config_t power = {
        .pin_bit_mask = 1ULL << BOARD_PWR_PIN,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&power));
    gpio_set_level(BOARD_PWR_PIN, 1);
    // Après board_restart la broche est encore verrouillée haute : on la libère une fois pilotée.
    gpio_hold_dis(BOARD_PWR_PIN);
}

static esp_err_t i2c_init(void)
{
    const i2c_master_bus_config_t bus = {
        .i2c_port = BOARD_I2C_PORT,
        .sda_io_num = BOARD_I2C_PIN_SDA,
        .scl_io_num = BOARD_I2C_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    return i2c_new_master_bus(&bus, &s_i2c_bus);
}

static esp_err_t expander_init(void)
{
    ESP_RETURN_ON_ERROR(
        esp_io_expander_new_i2c_tca9554(s_i2c_bus, ESP_IO_EXPANDER_I2C_TCA9554_ADDRESS_000, &s_expander),
        TAG, "TCA9554 introuvable");

    const uint32_t reset_pins = BOARD_LCD_RST_EXIO | BOARD_TOUCH_RST_EXIO;
    ESP_RETURN_ON_ERROR(esp_io_expander_set_dir(s_expander, reset_pins, IO_EXPANDER_OUTPUT), TAG, "direction expandeur");

    // Impulsion basse : l'écran et le tactile ne sortent du reset que par ces broches.
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(s_expander, reset_pins, 0), TAG, "reset bas");
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(s_expander, reset_pins, 1), TAG, "reset haut");
    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
}

static void backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    const ledc_channel_config_t channel = {
        .gpio_num = BOARD_LCD_PIN_BL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

static void backlight_set(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    const uint32_t duty = (1023 * percent) / 100;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0));
}

void board_set_backlight(uint8_t percent)
{
    backlight_set(percent);
}

static void battery_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit = {
        .unit_id = ADC_UNIT_1,
    };
    if (adc_oneshot_new_unit(&unit, &s_adc) != ESP_OK) {
        ESP_LOGW(TAG, "mesure batterie indisponible");
        s_adc = NULL;
        return;
    }

    const adc_oneshot_chan_cfg_t channel = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, ADC_CHANNEL_7, &channel));

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t cali = {
        .unit_id = ADC_UNIT_1,
        .chan = ADC_CHANNEL_7,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    s_adc_calibrated = adc_cali_create_scheme_curve_fitting(&cali, &s_adc_cali) == ESP_OK;
#endif
}

float board_battery_volts(void)
{
    if (s_adc == NULL) {
        return 0.0f;
    }

    int raw = 0;
    if (adc_oneshot_read(s_adc, ADC_CHANNEL_7, &raw) != ESP_OK) {
        return 0.0f;
    }

    int millivolts = 0;
    if (s_adc_calibrated) {
        if (adc_cali_raw_to_voltage(s_adc_cali, raw, &millivolts) != ESP_OK) {
            return 0.0f;
        }
    } else {
        // Sans calibration eFuse, 12 dB couvre environ 0 à 3,1 V sur la broche.
        millivolts = (raw * 3100) / 4095;
    }

    // Le pont de la carte divise la tension batterie par 3, avec la correction de la démo.
    return ((float)millivolts * 3.0f / 1000.0f) / 0.990476f;
}

void board_hold_power(void)
{
    gpio_hold_en(BOARD_PWR_PIN);
}

void board_restart(void)
{
    board_hold_power();
    esp_restart();
}

void board_power_off(void)
{
    backlight_set(0);
    // Sur batterie, baisser GPIO7 coupe l'alimentation. En USB, la carte reste alimentée.
    gpio_set_level(BOARD_PWR_PIN, 0);
}

// Sans ces pauses, la dalle restait blanche dès que le démarrage allait vite : aucun appareil USB pour
// freiner le journal (prise, batterie externe), ou compilation en -O2. L'étape exacte qui manque de
// temps n'est pas identifiée : ne pas les réduire sans essayer la carte sur batterie externe.
#define LCD_SETTLE_MS 200

static esp_err_t display_init(void)
{
    const spi_bus_config_t bus = SPD2010_PANEL_BUS_QSPI_CONFIG(
        BOARD_LCD_PIN_SCK,
        BOARD_LCD_PIN_DATA0,
        BOARD_LCD_PIN_DATA1,
        BOARD_LCD_PIN_DATA2,
        BOARD_LCD_PIN_DATA3,
        BOARD_LCD_H_RES * 80 * sizeof(uint16_t));
    ESP_RETURN_ON_ERROR(spi_bus_initialize(BOARD_LCD_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "bus QSPI");

    // Mode 0 et 40 MHz : réglage retenu pour ce panneau, plus stable que 80 MHz.
    const esp_lcd_panel_io_spi_config_t io = {
        .cs_gpio_num = BOARD_LCD_PIN_CS,
        .dc_gpio_num = GPIO_NUM_NC,
        .spi_mode = 0,
        .pclk_hz = 40 * 1000 * 1000,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 32,
        .lcd_param_bits = 8,
        .flags.quad_mode = true,
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)BOARD_LCD_HOST, &io, &s_panel_io),
        TAG, "IO panneau");

    const spd2010_vendor_config_t vendor = {
        .flags.use_qspi_interface = 1,
    };
    const esp_lcd_panel_dev_config_t panel = {
        .reset_gpio_num = GPIO_NUM_NC,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = (void *)&vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_spd2010(s_panel_io, &panel, &s_panel), TAG, "driver SPD2010");
    vTaskDelay(pdMS_TO_TICKS(LCD_SETTLE_MS));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "reset panneau");
    vTaskDelay(pdMS_TO_TICKS(LCD_SETTLE_MS));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "init panneau");
    vTaskDelay(pdMS_TO_TICKS(LCD_SETTLE_MS));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "allumage panneau");
    vTaskDelay(pdMS_TO_TICKS(LCD_SETTLE_MS));
    return ESP_OK;
}

static esp_err_t touch_init(void)
{
    esp_lcd_panel_io_handle_t touch_io = NULL;
    esp_lcd_panel_io_i2c_config_t io = ESP_LCD_TOUCH_IO_I2C_SPD2010_CONFIG();
    // 100 kHz : le macro du pilote fixe cette cadence. À 400 kHz, la lecture de version passe,
    // puis l'écriture CPU Start est refusée par le bus.
    io.scl_speed_hz = 100000;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c_bus, &io, &touch_io), TAG, "IO tactile");

    const esp_lcd_touch_config_t config = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = BOARD_TOUCH_PIN_INT,
        .levels = {
            .reset = 0,
            .interrupt = 0,
        },
    };
    ESP_RETURN_ON_ERROR(esp_lcd_touch_new_i2c_spd2010(touch_io, &config, &s_touch), TAG, "driver tactile");

    // Le pilote laisse GPIO4 flottant. Sans rappel au haut, l'interruption ne donne pas de front franc.
    ESP_RETURN_ON_ERROR(gpio_set_pull_mode(BOARD_TOUCH_PIN_INT, GPIO_PULLUP_ONLY), TAG, "rappel tactile");

    // Après reset, le SPD2010 reste en BIOS puis en CPU. Chaque lecture avance cet état.
    // Un échec I2C ne doit pas redémarrer la carte : le cycle LVGL réessaiera.
    int started = 0;
    for (int i = 0; i < 12; i++) {
        if (esp_lcd_touch_read_data(s_touch) == ESP_OK) {
            started++;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    ESP_LOGI(TAG, "tactile amorcé %d/12, INT %d", started, gpio_get_level(BOARD_TOUCH_PIN_INT));
    return ESP_OK;
}

static void round_area(lv_area_t *area)
{
    // Le SPD2010 n'accepte une fenêtre que si x commence sur un multiple de 4 et finit sur 4n+3.
    area->x1 = (area->x1 >> 2) << 2;
    area->x2 = ((area->x2 >> 2) << 2) + 3;
}

static bool lcd_flush_done(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
    (void)panel_io;
    (void)edata;
    (void)user_ctx;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_lcd_flush_done, &woken);
    return woken == pdTRUE;
}

static void lcd_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *color_map)
{
    const int32_t width = lv_area_get_width(area);
    const int32_t height = lv_area_get_height(area);
    const lv_draw_buf_t *draw_buf = lv_display_get_buf_active(disp);
    const uint32_t stride = (draw_buf != NULL && draw_buf->header.stride != 0)
        ? draw_buf->header.stride
        : (uint32_t)width * sizeof(uint16_t);
    const size_t row_bytes = (size_t)width * sizeof(uint16_t);

    // Le panneau attend les octets dans l'ordre du fil, comme le faisait le port LVGL.
    if (stride == row_bytes) {
        lv_draw_sw_rgb565_swap(color_map, (uint32_t)(width * height));
    } else {
        for (int32_t row = 0; row < height; row++) {
            lv_draw_sw_rgb565_swap(color_map + (size_t)row * stride, (uint32_t)width);
        }
    }

    for (int32_t y = 0; y < height;) {
        int32_t lines = height - y;
        if (lines > LCD_BOUNCE_LINES) {
            lines = LCD_BOUNCE_LINES;
        }
        while (lines > 1 && row_bytes * (size_t)lines > s_lcd_bounce_bytes) {
            lines--;
        }

        uint8_t *dst = s_lcd_bounce;
        const uint8_t *src = color_map + (size_t)y * stride;
        for (int32_t row = 0; row < lines; row++) {
            memcpy(dst, src, row_bytes);
            dst += row_bytes;
            src += stride;
        }

        xSemaphoreTake(s_lcd_flush_done, 0);
        const esp_err_t err = esp_lcd_panel_draw_bitmap(
            s_panel, area->x1, area->y1 + y, area->x2 + 1, area->y1 + y + lines, s_lcd_bounce);
        // Sans ce délai, un transfert perdu bloquerait LVGL et le visage resterait figé.
        if (err != ESP_OK || xSemaphoreTake(s_lcd_flush_done, pdMS_TO_TICKS(100)) != pdTRUE) {
            ESP_LOGE(TAG, "envoi écran incomplet");
            break;
        }
        y += lines;
    }

    if (lv_display_flush_is_last(disp)) {
        s_frames++;
    }
    lv_display_flush_ready(disp);
}

static esp_err_t lvgl_init(void)
{
    const lvgl_port_cfg_t port = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port), TAG, "port LVGL");

    const lvgl_port_display_cfg_t display = {
        .io_handle = s_panel_io,
        .panel_handle = s_panel,
        .buffer_size = BOARD_LCD_H_RES * 40,
        .double_buffer = true,
        .hres = BOARD_LCD_H_RES,
        .vres = BOARD_LCD_V_RES,
        .rounder_cb = round_area,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = true,
            // Les deux tampons d'écran tiennent sinon en RAM interne, et le TLS de la voix n'a plus de place.
            .buff_spiram = true,
            .swap_bytes = true,
        },
    };
    ESP_RETURN_ON_FALSE(lvgl_port_lock(0), ESP_ERR_TIMEOUT, TAG, "verrou LVGL création");
    s_display = lvgl_port_add_disp(&display);
    ESP_RETURN_ON_FALSE(s_display != NULL, ESP_FAIL, TAG, "ajout écran LVGL");

    s_lcd_bounce_bytes = (size_t)BOARD_LCD_H_RES * LCD_BOUNCE_LINES * sizeof(uint16_t);
    s_lcd_bounce = heap_caps_aligned_alloc(64, s_lcd_bounce_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    ESP_RETURN_ON_FALSE(s_lcd_bounce != NULL, ESP_ERR_NO_MEM, TAG, "tampon DMA écran");
    s_lcd_flush_done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_lcd_flush_done != NULL, ESP_ERR_NO_MEM, TAG, "sémaphore écran");

    ESP_RETURN_ON_FALSE(lvgl_port_lock(100), ESP_ERR_TIMEOUT, TAG, "verrou LVGL écran");
    const esp_lcd_panel_io_callbacks_t flush_cbs = {
        .on_color_trans_done = lcd_flush_done,
    };
    const esp_err_t cb_err = esp_lcd_panel_io_register_event_callbacks(s_panel_io, &flush_cbs, NULL);
    if (cb_err == ESP_OK) {
        lv_display_set_flush_cb(s_display, lcd_flush);
    }
    lvgl_port_unlock();
    lvgl_port_unlock();
    ESP_RETURN_ON_ERROR(cb_err, TAG, "rappel fin écran");

    const lvgl_port_touch_cfg_t touch = {
        .disp = s_display,
        .handle = s_touch,
    };
    lv_indev_t *indev = lvgl_port_add_touch(&touch);
    ESP_RETURN_ON_FALSE(indev != NULL, ESP_FAIL, TAG, "ajout tactile LVGL");

    // Avec une broche d'interruption, le port LVGL ne lit le tactile que sur un front.
    // Le SPD2010 garde INT bas tant qu'on ne l'a pas relu : le front peut déjà être passé,
    // et le doigt n'est alors jamais vu. La démo Waveshare interroge le tactile à chaque cycle.
    ESP_RETURN_ON_FALSE(lvgl_port_lock(100), ESP_ERR_TIMEOUT, TAG, "verrou LVGL tactile");
    lv_indev_set_mode(indev, LV_INDEV_MODE_TIMER);
    lvgl_port_unlock();
    return ESP_OK;
}

esp_err_t board_init(void)
{
    power_hold();
    backlight_init();
    battery_init();

    ESP_RETURN_ON_ERROR(i2c_init(), TAG, "I2C");
    ESP_RETURN_ON_ERROR(expander_init(), TAG, "expandeur");
    ESP_RETURN_ON_ERROR(display_init(), TAG, "écran");
    ESP_RETURN_ON_ERROR(touch_init(), TAG, "tactile");
    vTaskDelay(pdMS_TO_TICKS(LCD_SETTLE_MS));
    ESP_RETURN_ON_ERROR(lvgl_init(), TAG, "LVGL");

    // Le rétroéclairage reste éteint jusqu'au premier dessin, pour éviter un flash blanc.
    backlight_set(80);
    ESP_LOGI(TAG, "Carte prête");
    return ESP_OK;
}
