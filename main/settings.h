#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define SETTINGS_SSID_MAX 32
#define SETTINGS_PASS_MAX 64
#define SETTINGS_KEY_MAX 256

esp_err_t settings_init(void);
bool settings_has_wifi(void);
esp_err_t settings_load_wifi(char *ssid, size_t ssid_len, char *pass, size_t pass_len);
esp_err_t settings_save_wifi(const char *ssid, const char *pass);
esp_err_t settings_clear_wifi(void);
bool settings_has_gemini(void);
esp_err_t settings_load_gemini(char *key, size_t key_len);
esp_err_t settings_save_gemini(const char *key);
uint8_t settings_load_volume(uint8_t fallback);
esp_err_t settings_save_volume(uint8_t volume);
