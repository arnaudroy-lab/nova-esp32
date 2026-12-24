#pragma once

#include "esp_http_server.h"

// Surveille une version fraîchement reçue : validée si la page web répond, abandonnée sinon.
void update_start(void);
// Reçoit le fichier .bin envoyé par la page, l'installe puis redémarre. L'appelant a vérifié le code.
esp_err_t update_receive(httpd_req_t *req);
