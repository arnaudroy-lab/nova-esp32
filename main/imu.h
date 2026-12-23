#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t imu_init(void);
bool imu_read_accel(int16_t *x, int16_t *y, int16_t *z);
