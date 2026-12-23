#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

esp_err_t clock_start(void);
bool clock_format_now(char *out, size_t out_len);
