#include "settings.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "settings";
static const char *NS = "grokdot";

// Une clé qui ne sert plus n'a pas à rester lisible dans la flash.
static void drop_grok_settings(void)
{
    nvs_handle_t handle;
    if (nvs_open(NS, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    const bool had_key = nvs_erase_key(handle, "key") == ESP_OK;
    const bool had_voice = nvs_erase_key(handle, "voice") == ESP_OK;
    if (had_key || had_voice) {
        nvs_commit(handle);
        ESP_LOGI(TAG, "anciens réglages Grok effacés");
    }
    nvs_close(handle);
}

esp_err_t settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err == ESP_OK) {
        drop_grok_settings();
    }
    return err;
}

static bool read_str(const char *key, char *out, size_t out_len)
{
    nvs_handle_t handle;
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    size_t len = out_len;
    const esp_err_t err = nvs_get_str(handle, key, out, &len);
    nvs_close(handle);
    return err == ESP_OK && out[0] != '\0';
}

esp_err_t settings_save_networks(const wifi_list_t *list)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(handle, "nets", list, sizeof(*list));
    if (err == ESP_OK) {
        // L'ancien réseau unique ne doit pas garder une copie du mot de passe.
        nvs_erase_key(handle, "ssid");
        nvs_erase_key(handle, "pass");
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

void settings_load_networks(wifi_list_t *list)
{
    memset(list, 0, sizeof(*list));
    nvs_handle_t handle;
    if (nvs_open(NS, NVS_READONLY, &handle) == ESP_OK) {
        size_t len = sizeof(*list);
        const esp_err_t err = nvs_get_blob(handle, "nets", list, &len);
        nvs_close(handle);
        if (err == ESP_OK && len == sizeof(*list)) {
            return;
        }
        memset(list, 0, sizeof(*list));
    }
    // Mise à jour depuis la version à un seul réseau : on le reprend.
    char ssid[SETTINGS_SSID_MAX + 1];
    char pass[SETTINGS_PASS_MAX + 1];
    if (read_str("ssid", ssid, sizeof(ssid))) {
        if (!read_str("pass", pass, sizeof(pass))) {
            pass[0] = '\0';
        }
        wifi_list_put(list, ssid, pass);
        settings_save_networks(list);
    }
}

bool settings_has_gemini(void)
{
    char key[SETTINGS_KEY_MAX + 1];
    return read_str("gkey", key, sizeof(key));
}

esp_err_t settings_load_gemini(char *key, size_t key_len)
{
    if (!read_str("gkey", key, key_len)) {
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

esp_err_t settings_save_gemini(const char *key)
{
    if (key == NULL || key[0] == '\0') {
        return ESP_OK;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(handle, "gkey", key);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    // La valeur ne doit jamais apparaître dans le journal.
    ESP_LOGI(TAG, "clé Gemini enregistrée");
    return err;
}

uint8_t settings_load_volume(uint8_t fallback)
{
    nvs_handle_t handle;
    uint8_t volume = fallback;
    if (nvs_open(NS, NVS_READONLY, &handle) == ESP_OK) {
        // Absent au premier démarrage : la valeur par défaut reste en place.
        nvs_get_u8(handle, "volume", &volume);
        nvs_close(handle);
    }
    return volume;
}

esp_err_t settings_save_volume(uint8_t volume)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, "volume", volume);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

bool settings_load_wake(void)
{
    nvs_handle_t handle;
    uint8_t enabled = 1;
    if (nvs_open(NS, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "wake", &enabled);
        nvs_close(handle);
    }
    return enabled != 0;
}

esp_err_t settings_save_wake(bool enabled)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, "wake", enabled ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

esp_err_t settings_load_access(char *pass, size_t pass_len)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_get_str(handle, "access", pass, &pass_len);
    nvs_close(handle);
    return err;
}

esp_err_t settings_save_access(const char *pass)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    if (pass[0] == '\0') {
        err = nvs_erase_key(handle, "access");
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    } else {
        err = nvs_set_str(handle, "access", pass);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

esp_err_t settings_load_alarms(void *data, size_t len)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }
    size_t stored = len;
    err = nvs_get_blob(handle, "alarms", data, &stored);
    nvs_close(handle);
    return err == ESP_OK && stored != len ? ESP_ERR_INVALID_SIZE : err;
}

esp_err_t settings_save_alarms(const void *data, size_t len)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(handle, "alarms", data, len);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

esp_err_t settings_load_city(char *city, size_t city_len)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_get_str(handle, "city", city, &city_len);
    nvs_close(handle);
    return err;
}

esp_err_t settings_save_city(const char *city)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(handle, "city", city);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}
