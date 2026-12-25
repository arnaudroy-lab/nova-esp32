#include "version.h"

#include <stddef.h>

// Lit « 1 », « 1.2 » ou « 1.2.3 », précédé ou non d'un « v ».
static bool parse(const char *text, long parts[3])
{
    if (text == NULL) {
        return false;
    }
    if (*text == 'v' || *text == 'V') {
        text++;
    }
    parts[0] = parts[1] = parts[2] = 0;
    for (int i = 0; i < 3; i++) {
        if (*text < '0' || *text > '9') {
            return false;
        }
        while (*text >= '0' && *text <= '9') {
            // Borné : un tag aberrant ne doit pas déborder.
            if (parts[i] > 100000) {
                return false;
            }
            parts[i] = parts[i] * 10 + (*text++ - '0');
        }
        if (*text == '\0') {
            return true;
        }
        if (*text++ != '.') {
            return false;
        }
    }
    return false;
}

bool version_newer(const char *candidate, const char *current)
{
    long a[3];
    long b[3];
    if (!parse(candidate, a) || !parse(current, b)) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (a[i] != b[i]) {
            return a[i] > b[i];
        }
    }
    return false;
}
