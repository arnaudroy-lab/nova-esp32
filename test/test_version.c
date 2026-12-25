// cc -Imain test/test_version.c main/version.c -o /tmp/test_version && /tmp/test_version
#include <assert.h>
#include <stdio.h>

#include "version.h"

int main(void)
{
    assert(version_newer("v1.2.0", "1.1.0"));
    assert(version_newer("1.1.1", "1.1.0"));
    // Comparaison par nombres, pas par caractères.
    assert(version_newer("v1.10", "1.9.9"));
    assert(version_newer("2", "1.9"));
    assert(!version_newer("v1.1.0", "1.1.0"));
    assert(!version_newer("v1.0.9", "1.1.0"));
    // Illisible : rien n'est proposé.
    assert(!version_newer("v1.2.0-rc1", "1.1.0"));
    assert(!version_newer("v1.2.0", "e31ce86"));
    assert(!version_newer("", "1.1.0"));
    assert(!version_newer(NULL, "1.1.0"));
    assert(!version_newer("1.2.3.4", "1.1.0"));
    assert(!version_newer("v99999999999", "1.1.0"));
    puts("ok");
    return 0;
}
