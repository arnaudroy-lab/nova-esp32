#include "settings.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "settings";
static prefs_t s_prefs;
static const char *NS = "novadot";
// Nom sous lequel les versions précédentes rangeaient les réglages.
static const char *OLD_NS = "grokdot";
#define MIGRATE_MAX 24
// Le plus gros réglage est un bloc (réseaux ou rappels), sous 1 Ko.
#define MIGRATE_VALUE_MAX 1024

static esp_err_t copy_entry(nvs_handle_t from, nvs_handle_t to, const nvs_entry_info_t *info, void *buffer)
{
    size_t len = MIGRATE_VALUE_MAX;
    esp_err_t err;
    switch (info->type) {
    case NVS_TYPE_STR:
        err = nvs_get_str(from, info->key, buffer, &len);
        return err == ESP_OK ? nvs_set_str(to, info->key, buffer) : err;
    case NVS_TYPE_BLOB:
        err = nvs_get_blob(from, info->key, buffer, &len);
        return err == ESP_OK ? nvs_set_blob(to, info->key, buffer, len) : err;
    case NVS_TYPE_U8: {
        uint8_t value;
        err = nvs_get_u8(from, info->key, &value);
        return err == ESP_OK ? nvs_set_u8(to, info->key, value) : err;
    }
    default:
        return ESP_ERR_NOT_SUPPORTED;
    }
}

// Le projet a changé de nom : sans cette reprise, réseaux, clé, mot de passe et rappels seraient perdus.
static void migrate_settings(void)
{
    // Les clés sont relevées avant d'écrire : une écriture pendant le parcours peut le dérouter.
    static nvs_entry_info_t entries[MIGRATE_MAX];
    int count = 0;
    nvs_iterator_t it = NULL;
    esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, OLD_NS, NVS_TYPE_ANY, &it);
    while (err == ESP_OK && count < MIGRATE_MAX) {
        nvs_entry_info(it, &entries[count++]);
        err = nvs_entry_next(&it);
    }
    nvs_release_iterator(it);
    if (count == 0) {
        return;
    }

    nvs_handle_t from;
    nvs_handle_t to;
    if (nvs_open(OLD_NS, NVS_READWRITE, &from) != ESP_OK) {
        return;
    }
    if (nvs_open(NS, NVS_READWRITE, &to) != ESP_OK) {
        nvs_close(from);
        return;
    }
    void *buffer = malloc(MIGRATE_VALUE_MAX);
    err = buffer != NULL ? ESP_OK : ESP_ERR_NO_MEM;
    for (int i = 0; i < count && err == ESP_OK; i++) {
        err = copy_entry(from, to, &entries[i], buffer);
    }
    free(buffer);
    if (err == ESP_OK) {
        err = nvs_commit(to);
    }
    // L'ancien rangement n'est effacé qu'une fois tout recopié : sinon on réessaie au prochain démarrage.
    if (err == ESP_OK && nvs_erase_all(from) == ESP_OK) {
        nvs_commit(from);
        ESP_LOGI(TAG, "%d réglages repris sous le nouveau nom", count);
    } else {
        ESP_LOGE(TAG, "reprise des réglages impossible : %s", esp_err_to_name(err));
    }
    nvs_close(to);
    nvs_close(from);
}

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

static void load_prefs(void)
{
    prefs_defaults(&s_prefs);
    nvs_handle_t handle;
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    // Un bloc plus court, d'une version précédente, garde les valeurs par défaut des champs ajoutés.
    prefs_t stored = s_prefs;
    size_t len = sizeof(stored);
    if (nvs_get_blob(handle, "prefs", &stored, &len) == ESP_OK) {
        prefs_sanitize(&stored);
        s_prefs = stored;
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
        migrate_settings();
        drop_grok_settings();
        load_prefs();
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

uint8_t settings_load_theme(uint8_t fallback)
{
    nvs_handle_t handle;
    uint8_t mode = fallback;
    if (nvs_open(NS, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "theme", &mode);
        nvs_close(handle);
    }
    return mode;
}

esp_err_t settings_save_theme(uint8_t mode)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, "theme", mode);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

void settings_load_hermes(settings_hermes_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!read_str("hurl", out->url, sizeof(out->url))) {
        out->url[0] = '\0';
    }
    if (!read_str("hkey", out->key, sizeof(out->key))) {
        out->key[0] = '\0';
    }
    if (!read_str("hcid", out->client_id, sizeof(out->client_id))) {
        out->client_id[0] = '\0';
    }
    if (!read_str("hsec", out->secret, sizeof(out->secret))) {
        out->secret[0] = '\0';
    }
}

esp_err_t settings_save_hermes(const settings_hermes_t *config)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    const struct {
        const char *key;
        const char *value;
    } entries[] = {
        { "hurl", config->url },
        { "hkey", config->key },
        { "hcid", config->client_id },
        { "hsec", config->secret },
    };
    for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]) && err == ESP_OK; i++) {
        if (entries[i].value[0] != '\0') {
            err = nvs_set_str(handle, entries[i].key, entries[i].value);
        } else {
            // Un secret retiré ne doit pas rester lisible dans la flash.
            err = nvs_erase_key(handle, entries[i].key);
            err = err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

const prefs_t *settings_prefs(void)
{
    return &s_prefs;
}

esp_err_t settings_save_prefs(const prefs_t *prefs)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(handle, "prefs", prefs, sizeof(*prefs));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err == ESP_OK) {
        s_prefs = *prefs;
    }
    return err;
}
