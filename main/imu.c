#include "imu.h"

#include "board.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "imu";

static i2c_master_dev_handle_t s_dev;

static esp_err_t write_reg(uint8_t reg, uint8_t value)
{
    const uint8_t frame[2] = { reg, value };
    return i2c_master_transmit(s_dev, frame, sizeof(frame), 100);
}

static esp_err_t read_regs(uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, data, len, 100);
}

static bool probe(uint8_t address)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(board_i2c_bus(), &cfg, &s_dev) != ESP_OK) {
        return false;
    }
    uint8_t who = 0;
    if (read_regs(0x00, &who, 1) == ESP_OK && who == 0x05) {
        ESP_LOGI(TAG, "QMI8658 à 0x%02x", address);
        return true;
    }
    i2c_master_bus_rm_device(s_dev);
    s_dev = NULL;
    return false;
}

esp_err_t imu_init(void)
{
    // L'adresse dépend du câblage de SA0 : on teste les deux possibles.
    if (!probe(0x6B) && !probe(0x6A)) {
        ESP_LOGW(TAG, "capteur d'inclinaison absent");
        return ESP_ERR_NOT_FOUND;
    }

    // Auto-incrément et petit-boutiste, pour lire les axes d'un seul coup.
    if (write_reg(0x02, 0x40) != ESP_OK || write_reg(0x03, 0x06) != ESP_OK || write_reg(0x08, 0x01) != ESP_OK) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

bool imu_read_accel(int16_t *x, int16_t *y, int16_t *z)
{
    if (s_dev == NULL) {
        return false;
    }
    uint8_t raw[6];
    if (read_regs(0x35, raw, sizeof(raw)) != ESP_OK) {
        return false;
    }
    *x = (int16_t)(raw[0] | (raw[1] << 8));
    *y = (int16_t)(raw[2] | (raw[3] << 8));
    *z = (int16_t)(raw[4] | (raw[5] << 8));
    return true;
}
