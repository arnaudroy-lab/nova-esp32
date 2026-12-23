#pragma once

#include <stdbool.h>
#include <time.h>

#include "esp_err.h"

esp_err_t pcf85063_init(void);
bool pcf85063_read(struct tm *out);
esp_err_t pcf85063_write(const struct tm *time);
