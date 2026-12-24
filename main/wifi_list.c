#include "wifi_list.h"

#include <stdio.h>
#include <string.h>

int wifi_list_count(const wifi_list_t *list)
{
    int count = 0;
    while (count < WIFI_LIST_MAX && list->items[count].ssid[0] != '\0') {
        count++;
    }
    return count;
}

static int index_of(const wifi_list_t *list, const char *ssid)
{
    for (int i = 0; i < wifi_list_count(list); i++) {
        if (strcmp(list->items[i].ssid, ssid) == 0) {
            return i;
        }
    }
    return -1;
}

const wifi_net_t *wifi_list_find(const wifi_list_t *list, const char *ssid)
{
    const int i = index_of(list, ssid);
    return i >= 0 ? &list->items[i] : NULL;
}

bool wifi_list_put(wifi_list_t *list, const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    // Copie d'abord : ssid et pass peuvent pointer dans la liste que l'on décale.
    wifi_net_t net = { 0 };
    snprintf(net.ssid, sizeof(net.ssid), "%s", ssid);
    snprintf(net.pass, sizeof(net.pass), "%s", pass != NULL ? pass : "");
    int slot = index_of(list, net.ssid);
    if (slot < 0) {
        const int count = wifi_list_count(list);
        slot = count < WIFI_LIST_MAX ? count : WIFI_LIST_MAX - 1;
    }
    memmove(&list->items[1], &list->items[0], (size_t)slot * sizeof(net));
    list->items[0] = net;
    return true;
}

bool wifi_list_remove(wifi_list_t *list, const char *ssid)
{
    const int i = index_of(list, ssid);
    if (i < 0) {
        return false;
    }
    memmove(&list->items[i], &list->items[i + 1], (size_t)(WIFI_LIST_MAX - 1 - i) * sizeof(list->items[0]));
    memset(&list->items[WIFI_LIST_MAX - 1], 0, sizeof(list->items[0]));
    return true;
}

int wifi_list_order(const wifi_list_t *list, const int8_t rssi[WIFI_LIST_MAX], int out[WIFI_LIST_MAX])
{
    const int count = wifi_list_count(list);
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (rssi[i] == WIFI_LIST_UNSEEN) {
            continue;
        }
        // Insertion triée : cinq éléments au plus.
        int at = n++;
        while (at > 0 && rssi[out[at - 1]] < rssi[i]) {
            out[at] = out[at - 1];
            at--;
        }
        out[at] = i;
    }
    if (n == 0) {
        for (int i = 0; i < count; i++) {
            out[n++] = i;
        }
    }
    return n;
}
