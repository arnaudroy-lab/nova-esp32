#pragma once

#include <stdbool.h>
#include <stddef.h>

// Cherche une nouvelle release GitHub une minute après le démarrage, puis une fois par jour.
void release_start(void);
// Lance une recherche ou l'installation de la version trouvée. Faux si ce n'est pas possible maintenant.
bool release_check(void);
bool release_install(void);
// Version plus récente trouvée sur GitHub ; faux s'il n'y en a pas. Sert à l'écran.
bool release_available(char *version, size_t len);
// État en JSON pour la page, à libérer par l'appelant ; NULL si la mémoire manque.
char *release_json(void);
