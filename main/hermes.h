#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define HERMES_URL_MAX 128
#define HERMES_KEY_MAX 128
#define HERMES_CLIENT_ID_MAX 64
#define HERMES_SECRET_MAX 128
#define HERMES_QUESTION_MAX 512

// Appelée depuis la tâche Hermes ; text est la réponse ou la cause de l'échec.
typedef void (*hermes_done_t)(uint32_t ticket, bool ok, const char *text);

// Lit les réglages et crée la tâche ; à appeler depuis une pile en RAM interne.
void hermes_init(void);
bool hermes_configured(void);
// Adresse enregistrée, seule valeur que la page a le droit de relire.
void hermes_url(char *out, size_t out_len);
// Un champ vide garde la valeur actuelle. ESP_ERR_INVALID_ARG si une valeur est refusée.
esp_err_t hermes_save(const char *url, const char *key, const char *client_id, const char *secret);
esp_err_t hermes_clear(void);
// Faux si non réglé ou si une demande est déjà en cours.
bool hermes_ask(const char *question, uint32_t ticket, hermes_done_t done);
