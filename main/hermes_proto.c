#include "hermes_proto.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#define SCHEME "https://"

bool hermes_normalize_url(const char *in, char *out, size_t out_len)
{
    while (*in == ' ') {
        in++;
    }
    size_t len = strlen(in);
    while (len > 0 && (in[len - 1] == ' ' || in[len - 1] == '/')) {
        len--;
    }
    // L'adresse « /v1 » des clients OpenAI est tolérée : le chemin est ajouté à l'appel.
    if (len >= 3 && strncmp(in + len - 3, "/v1", 3) == 0) {
        len -= 3;
    }
    if (strstr(in, "://") != NULL) {
        if (strncmp(in, SCHEME, strlen(SCHEME)) != 0 || len < strlen(SCHEME)) {
            return false;
        }
        in += strlen(SCHEME);
        len -= strlen(SCHEME);
    }
    for (size_t i = 0; i < len; i++) {
        const char c = in[i];
        if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != ':') {
            return false;
        }
    }
    if (len == 0) {
        return false;
    }
    const int n = snprintf(out, out_len, SCHEME "%.*s", (int)len, in);
    return n > 0 && (size_t)n < out_len;
}

bool hermes_valid_secret(const char *text, size_t max_len)
{
    const size_t len = strlen(text);
    if (len == 0 || len > max_len) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (text[i] < 0x21 || text[i] > 0x7E) {
            return false;
        }
    }
    return true;
}

void hermes_clip(char *text, size_t max)
{
    if (strlen(text) <= max) {
        return;
    }
    while (max > 0 && ((unsigned char)text[max] & 0xC0) == 0x80) {
        max--;
    }
    text[max] = '\0';
}

bool hermes_reply_text(const char *json, size_t len, char *out, size_t out_len)
{
    cJSON *root = cJSON_ParseWithLength(json, len);
    const cJSON *choice = cJSON_GetArrayItem(cJSON_GetObjectItem(root, "choices"), 0);
    const char *content = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(choice, "message"), "content"));
    const bool found = content != NULL && content[0] != '\0' && out_len > 0;
    if (found) {
        const size_t size = strlen(content);
        const size_t copy = size < out_len ? size : out_len - 1;
        memcpy(out, content, copy);
        out[copy] = '\0';
        // La copie a pu s'arrêter au milieu d'un caractère.
        if (copy < size) {
            size_t end = copy;
            while (end > 0 && ((unsigned char)content[end] & 0xC0) == 0x80) {
                end--;
            }
            out[end] = '\0';
        }
    }
    cJSON_Delete(root);
    return found;
}

const char *hermes_status_message(int status)
{
    switch (status) {
    case 401:
        return "Hermes refuse la clé.";
    case 302:
    case 403:
        return "Cloudflare refuse le jeton d'accès.";
    case 502:
    case 503:
    case 530:
        return "Hermes ne répond pas : l'ordinateur est peut-être éteint ou en veille.";
    case 504:
    case 524:
        return "Hermes a mis trop de temps à répondre.";
    case 0:
        return "Hermes injoignable ou trop long à répondre.";
    default:
        return "Hermes a renvoyé une erreur.";
    }
}
