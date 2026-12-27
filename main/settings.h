#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "prefs.h"
#include "wifi_list.h"

#define SETTINGS_SSID_MAX 32
#define SETTINGS_PASS_MAX 64
#define SETTINGS_KEY_MAX 256
#define SETTINGS_ACCESS_MIN 8
#define SETTINGS_ACCESS_MAX 32

// Liaison avec Hermes : adresse, clé de son API et jeton Cloudflare Access.
typedef struct {
    char url[129];
    char key[129];
    char client_id[65];
    char secret[129];
} settings_hermes_t;

esp_err_t settings_init(void);
// Liste des réseaux connus ; vide si aucun.
void settings_load_networks(wifi_list_t *list);
esp_err_t settings_save_networks(const wifi_list_t *list);
bool settings_has_gemini(void);
esp_err_t settings_load_gemini(char *key, size_t key_len);
esp_err_t settings_save_gemini(const char *key);
uint8_t settings_load_volume(uint8_t fallback);
esp_err_t settings_save_volume(uint8_t volume);
// Écoute de « Hey Nova » ; activée tant que rien n'est enregistré.
bool settings_load_wake(void);
esp_err_t settings_save_wake(bool enabled);
// Mot de passe de la page de réglage ; une chaîne vide l'efface.
esp_err_t settings_load_access(char *pass, size_t pass_len);
esp_err_t settings_save_access(const char *pass);
// Bloc des alarmes enregistrées ; refusé si sa taille a changé d'une version à l'autre.
esp_err_t settings_load_alarms(void *data, size_t len);
esp_err_t settings_save_alarms(const void *data, size_t len);
// Ville du bulletin météo ; chaîne vide si aucune.
esp_err_t settings_load_city(char *city, size_t city_len);
esp_err_t settings_save_city(const char *city);
// Choix du thème de fête (festive_mode_t).
uint8_t settings_load_theme(uint8_t fallback);
esp_err_t settings_save_theme(uint8_t mode);
// Champs vides si rien n'est enregistré.
void settings_load_hermes(settings_hermes_t *out);
esp_err_t settings_save_hermes(const settings_hermes_t *config);
// Paramètres réglables ; lus en mémoire, donc utilisables depuis toute tâche.
const prefs_t *settings_prefs(void);
// Écrit en flash : pile en RAM interne obligatoire.
esp_err_t settings_save_prefs(const prefs_t *prefs);
