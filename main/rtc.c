#include "rtc.h"

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "rtc";

#define PCF85063_ADDR 0x51
#define PCF85063_CTRL1 0x00
#define PCF85063_SECONDS 0x04

static i2c_master_dev_handle_t s_dev;

static uint8_t dec_to_bcd(int value)
{
    return (uint8_t)(((value / 10) << 4) | (value % 10));
}

static int bcd_to_dec(uint8_t value)
{
    return ((value >> 4) * 10) + (value & 0x0F);
}

static esp_err_t write_regs(uint8_t reg, const uint8_t *data, size_t len)
{
    uint8_t frame[8];
    if (len + 1 > sizeof(frame)) {
        return ESP_ERR_INVALID_SIZE;
    }
    frame[0] = reg;
    for (size_t i = 0; i < len; i++) {
        frame[i + 1] = data[i];
    }
    return i2c_master_transmit(s_dev, frame, len + 1, 100);
}

static esp_err_t read_regs(uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, data, len, 100);
}

esp_err_t pcf85063_init(void)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = PCF85063_ADDR,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(board_i2c_bus(), &cfg, &s_dev) != ESP_OK) {
        ESP_LOGW(TAG, "horloge absente");
        return ESP_ERR_NOT_FOUND;
    }

    // 24 h et capacité 12,5 pF, comme la démo de la carte. On ne remet pas l'heure à zéro.
    const uint8_t ctrl = 0x01;
    if (write_regs(PCF85063_CTRL1, &ctrl, 1) != ESP_OK) {
        ESP_LOGW(TAG, "horloge muette");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "PCF85063 prêt");
    return ESP_OK;
}

bool pcf85063_read(struct tm *out)
{
    if (s_dev == NULL || out == NULL) {
        return false;
    }

    uint8_t raw[7];
    if (read_regs(PCF85063_SECONDS, raw, sizeof(raw)) != ESP_OK) {
        return false;
    }
    // Le bit haut des secondes indique que l'oscillateur s'est arrêté : l'heure n'est plus fiable.
    if ((raw[0] & 0x80) != 0) {
        return false;
    }

    out->tm_sec = bcd_to_dec(raw[0] & 0x7F);
    out->tm_min = bcd_to_dec(raw[1] & 0x7F);
    out->tm_hour = bcd_to_dec(raw[2] & 0x3F);
    out->tm_mday = bcd_to_dec(raw[3] & 0x3F);
    out->tm_wday = bcd_to_dec(raw[4] & 0x07);
    out->tm_mon = bcd_to_dec(raw[5] & 0x1F) - 1;
    // Le circuit compte 0-99. On lit ces années comme 2000-2099.
    out->tm_year = bcd_to_dec(raw[6]) + 100;
    out->tm_isdst = -1;

    return out->tm_year >= 124 && out->tm_mon >= 0 && out->tm_mon <= 11 && out->tm_mday >= 1;
}

esp_err_t pcf85063_write(const struct tm *time)
{
    if (s_dev == NULL || time == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t raw[7] = {
        dec_to_bcd(time->tm_sec),
        dec_to_bcd(time->tm_min),
        dec_to_bcd(time->tm_hour),
        dec_to_bcd(time->tm_mday),
        dec_to_bcd(time->tm_wday),
        dec_to_bcd(time->tm_mon + 1),
        dec_to_bcd((time->tm_year + 1900) % 100),
    };
    return write_regs(PCF85063_SECONDS, raw, sizeof(raw));
}
