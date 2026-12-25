// cc -Imain test/test_festive.c main/festive.c -o /tmp/test_festive && /tmp/test_festive
#include <assert.h>
#include <stdio.h>

#include "festive.h"

int main(void)
{
    assert(!festive_active(FESTIVE_AUTO, 2026, 11, 30));
    assert(festive_active(FESTIVE_AUTO, 2026, 12, 1));
    assert(festive_active(FESTIVE_AUTO, 2027, 1, 5));
    assert(!festive_active(FESTIVE_AUTO, 2027, 1, 6));
    assert(festive_active(FESTIVE_ALWAYS, 2026, 7, 14));
    assert(!festive_active(FESTIVE_NEVER, 2026, 12, 25));
    // Horloge jamais réglée.
    assert(!festive_active(FESTIVE_AUTO, 1970, 1, 1));
    assert(festive_new_year(FESTIVE_AUTO, 2027, 1, 1, 0, 0));
    assert(!festive_new_year(FESTIVE_AUTO, 2027, 1, 1, 0, 10));
    assert(!festive_new_year(FESTIVE_AUTO, 2026, 12, 31, 23, 59));
    assert(!festive_new_year(FESTIVE_NEVER, 2027, 1, 1, 0, 0));
    assert(!festive_new_year(FESTIVE_AUTO, 1970, 1, 1, 0, 0));
    puts("fêtes : OK");
    return 0;
}
