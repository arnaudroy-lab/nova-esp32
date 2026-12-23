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
void net_wait_initial(void);
