#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_http_server.h"

typedef enum {
    UPDATE_OK,
    UPDATE_BAD_SIZE,
    UPDATE_NO_MEMORY,
    UPDATE_NOT_NOVA,
    UPDATE_WRONG_VERSION,
    UPDATE_BUSY,
    UPDATE_FAILED,
} update_result_t;

// Fournit la suite du fichier : nombre d'octets lus, ou 0 et moins en cas d'échec.
typedef int (*update_read_t)(void *ctx, char *out, size_t len);

// Une seule installation à la fois, qu'elle vienne d'un fichier ou de GitHub.
bool update_claim(void);
void update_unclaim(void);
// Écrit le firmware dans l'emplacement libre et le désigne au démarrage, sans redémarrer.
// version, si non NULL, est celle que le fichier doit annoncer. progress reçoit 0 à 100.
update_result_t update_apply(update_read_t read, void *ctx, int total, const char *version, volatile int *progress);

// Surveille une version fraîchement reçue : validée si la page web répond, abandonnée sinon.
void update_start(void);
// Reçoit le fichier .bin envoyé par la page, l'installe puis redémarre. L'appelant a vérifié le code.
esp_err_t update_receive(httpd_req_t *req);
