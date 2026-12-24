#pragma once

#include <stdbool.h>
#include <stdint.h>

// Réseaux Wi-Fi connus, le plus récemment utilisé en tête. Sans dépendance à la carte, pour le tester.

#define WIFI_LIST_MAX 5
#define WIFI_LIST_UNSEEN -128

typedef struct {
    char ssid[33];    // vide : case libre
    char pass[65];
} wifi_net_t;

typedef struct {
    wifi_net_t items[WIFI_LIST_MAX];
} wifi_list_t;

int wifi_list_count(const wifi_list_t *list);
const wifi_net_t *wifi_list_find(const wifi_list_t *list, const char *ssid);
// Ajoute ou met à jour, et place en tête. Liste pleine : le moins récemment utilisé sort.
bool wifi_list_put(wifi_list_t *list, const char *ssid, const char *pass);
bool wifi_list_remove(wifi_list_t *list, const char *ssid);
// Ordre des essais : les réseaux captés, du plus fort au plus faible. Aucun capté : tous, au cas où
// l'un d'eux masque son nom. rssi suit les cases de la liste. Rend le nombre de cases dans out.
int wifi_list_order(const wifi_list_t *list, const int8_t rssi[WIFI_LIST_MAX], int out[WIFI_LIST_MAX]);
