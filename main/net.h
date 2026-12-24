#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

esp_err_t net_start(void);
void net_open_setup(void);
bool net_setup_active(void);
bool net_is_online(void);
// Adresse de la carte ; faux si elle n'en a pas.
bool net_get_ip(char *out, size_t out_len);
// Code de la page de réglage, à montrer sur l'écran seulement ; NULL si la page n'en demande pas.
const char *net_get_code(void);
void net_wait_initial(void);
// Vrai si la page web est servie.
bool net_serving(void);
