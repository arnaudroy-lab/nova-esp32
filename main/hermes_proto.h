#pragma once

#include <stdbool.h>
#include <stddef.h>

// Logique de la liaison avec Hermes, sans matériel : elle se teste sur l'ordinateur.

// Accepte « hôte » ou « https://hôte[:port] » ; faux pour tout ce qui enverrait les secrets ailleurs ou en clair.
bool hermes_normalize_url(const char *in, char *out, size_t out_len);
// Clé ou jeton recopié tel quel dans un en-tête : ni espace ni retour à la ligne.
bool hermes_valid_secret(const char *text, size_t max_len);
// Raccourcit à max octets sans couper un caractère.
void hermes_clip(char *text, size_t max);
// Texte de la réponse d'une « chat completion » ; faux s'il n'y en a pas.
bool hermes_reply_text(const char *json, size_t len, char *out, size_t out_len);
// Cause à dire à la personne quand la demande échoue ; 0 si aucune réponse HTTP.
const char *hermes_status_message(int status);
