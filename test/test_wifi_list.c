// cc -Imain test/test_wifi_list.c main/wifi_list.c -o /tmp/test_wifi_list && /tmp/test_wifi_list
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "wifi_list.h"

int main(void)
{
    wifi_list_t list = { 0 };
    int order[WIFI_LIST_MAX];

    assert(!wifi_list_put(&list, "", "x") && wifi_list_count(&list) == 0);
    assert(wifi_list_put(&list, "maison", "a") && wifi_list_put(&list, "bureau", "b"));
    assert(strcmp(list.items[0].ssid, "bureau") == 0);
    // Même nom : mot de passe remplacé, pas de doublon.
    assert(wifi_list_put(&list, "maison", "c") && wifi_list_count(&list) == 2);
    assert(strcmp(list.items[0].ssid, "maison") == 0 && strcmp(wifi_list_find(&list, "maison")->pass, "c") == 0);

    // Pleine : le plus ancien sort.
    wifi_list_put(&list, "c", "");
    wifi_list_put(&list, "d", "");
    wifi_list_put(&list, "e", "");
    assert(wifi_list_count(&list) == 5 && wifi_list_put(&list, "f", ""));
    assert(wifi_list_count(&list) == 5 && wifi_list_find(&list, "bureau") == NULL);

    // f e d c maison : les plus forts d'abord, les absents écartés.
    const int8_t seen[WIFI_LIST_MAX] = { WIFI_LIST_UNSEEN, -70, WIFI_LIST_UNSEEN, -40, -55 };
    assert(wifi_list_order(&list, seen, order) == 3 && order[0] == 3 && order[1] == 4 && order[2] == 1);
    const int8_t none[WIFI_LIST_MAX] = { -128, -128, -128, -128, -128 };
    assert(wifi_list_order(&list, none, order) == 5 && order[0] == 0 && order[4] == 4);

    assert(wifi_list_remove(&list, "d") && !wifi_list_remove(&list, "d"));
    assert(wifi_list_count(&list) == 4 && strcmp(list.items[2].ssid, "c") == 0 && list.items[4].ssid[0] == '\0');

    puts("réseaux : OK");
    return 0;
}
