# Nova

[![Démo du projet](https://github.com/arnaudroy-lab/nova-esp32/blob/main/docs/presentation.jpg)](https://youtu.be/Trr8-hlnMiY)
[Vidéo d'illustration](https://youtu.be/Trr8-hlnMiY) : figurine générée par IA et voix de synthèse.

Assistant vocal de bureau (projet Nova Dot) sur la carte Waveshare ESP32-S3-Touch-LCD-1.46. L'écran rond montre un visage animé, et « Hey Nova » ou le maintien de l'écran lance une conversation avec Gemini Live.

- Conversation vocale, avec recherche Google pour la météo et les actualités
- Visage animé, émotions sonores, réactions au toucher et au mouvement
- Minuteurs, alarmes, rappels parlés et réveil avec bulletin
- Page web : contrôles, discussion écrite, rappels et réglages
- Jusqu'à 5 réseaux Wi-Fi et mise à jour sans fil, avec signalement des nouvelles versions publiées sur GitHub

## Carte

ESP32-S3R8 (deux cœurs à 240 MHz), 512 Ko de SRAM, 8 Mo de PSRAM, 16 Mo de flash, Wi-Fi 2,4 GHz. La SRAM interne est la ressource la plus rare : les gros tampons sont placés en PSRAM.

Carte utilisée : [Waveshare ESP32-S3-Touch-LCD-1.46 sur Amazon](https://www.amazon.fr/dp/B0DRJBVQ3X).

## Réglage

Au premier démarrage, ou si le réseau enregistré ne répond pas, le visage passe en réglage :

1. Rejoindre le Wi-Fi `Nova` depuis un téléphone, avec le code de 8 caractères affiché sur l'écran. Il change à chaque démarrage : si le téléphone avait déjà mémorisé `Nova`, lui faire oublier ce réseau.
2. Ouvrir `http://192.168.4.1` : la page s'affiche sur l'onglet Réglages.
3. Sous « Se connecter et clé Gemini », choisir le réseau, saisir son mot de passe et la clé [Google AI Studio](https://aistudio.google.com/apikey).

La carte retient jusqu'à 5 réseaux, listés sous « Réseaux connus ». Au démarrage et après une coupure, elle essaie d'abord le mieux capté. « Ajouter pour plus tard » enregistre un réseau hors de portée sans s'y connecter ; son mot de passe n'est alors pas vérifié.

Pour changer seulement la clé, laisser le réseau sur « Garder le réseau actuel ». Un réseau n'est enregistré qu'après une connexion réussie. Si le réseau connu ne répondait pas au démarrage, la carte le réessaie toutes les 30 secondes tant que personne n'est connecté au portail.

## Page web

Une fois la carte sur le réseau de la maison, la même page reste accessible à son adresse IP. Elle est rangée en cinq onglets : Nova (contrôles et discussion), Rappels, Émotions, Paramètres et Réglages. Glisser sur l'écran pour régler le volume affiche l'adresse et le code demandé par la page. Ce code change à chaque démarrage, sauf si un mot de passe est défini sous « Accès » dans les Réglages (8 à 32 caractères, sans accents) ; il n'est alors plus affiché. En cas d'oubli, démarrer la carte hors de portée du Wi-Fi : la page du réseau « Nova » ne le demande pas et permet d'en changer. La page est en HTTP : quelqu'un d'autre sur le réseau de la maison pourrait intercepter ce qui y est saisi.

L'onglet Émotions a douze boutons qui déclenchent chacun une expression pendant quelques secondes. Ils sont refusés pendant une conversation.

Les contrôles de l'onglet Nova permettent de mettre la carte en veille et de désactiver « Hey Nova ». Désactivé, le micro reste coupé au repos et après une réponse ; maintenir l'écran permet toujours de parler. Le choix est conservé après extinction.

L'onglet Rappels et la voix partagent la même liste (8 au plus) : « mets un minuteur de 10 minutes », « réveille-moi à 7 h tous les jours », « annule l'alarme ». La sonnerie s'arrête d'un toucher, ou seule après une minute. Les alarmes sont conservées après extinction, pas les minuteurs. La carte doit être alimentée pour sonner.

Un rappel peut avoir un texte (« rappelle-moi de sortir les poubelles à 19 h ») : après le carillon, Nova le dit à voix haute et l'affiche jusqu'au toucher. Une alarme peut aussi demander un bulletin : une fois arrêtée d'un toucher ou depuis la page, Nova donne la date, la météo et les actualités. La ville se règle dans les Réglages, sous « Météo du réveil ».

Sous « Discuter », dans l'onglet Nova, on envoie une question tapée ; Nova répond à voix haute, sans rouvrir le micro ensuite. La réponse n'est pas affichée en texte.

Quand la carte ne répond plus, la page l'indique par un bandeau ; si le code n'est plus valide, elle revient à sa saisie.

Chaque émotion déclenchée par un geste ou par la page s'accompagne d'un petit son, au volume réglé (0 % les coupe). Les expressions choisies par Gemini pendant une conversation restent silencieuses.

Le Wi-Fi de réglage est protégé en WPA2 ; la page reste en HTTP à l'intérieur de ce réseau. La clé et le mot de passe sont stockés sans chiffrement sur la carte : utiliser une clé dédiée à cet appareil, avec un plafond de dépense.

## Utilisation

| Geste | Effet |
|---|---|
| Dire « Hey Nova » | La carte écoute ; un silence termine la phrase |
| Maintenir l'écran | Parler, puis relâcher |
| Toucher bref pendant la réflexion ou la réponse | Interrompt la réponse |
| Maintien pendant la réponse | Interrompt et écoute aussitôt |
| Toucher bref au repos, hors des yeux | Clignement |
| Toucher bref sur un œil | Clin d'œil de cet œil |
| Caresser de gauche à droite, deux ou trois allers-retours | Petits cœurs |
| Secouer d'un coup | Surprise |
| Secouer pendant plus d'une seconde | Vertige, yeux en spirale |
| Secouer trois fois en moins de 30 s | Air boudeur |
| Tenir la carte tête en bas | Petites pupilles qui tremblent, gouttes de sueur |
| Glisser franchement vers le haut ou le bas | Volume, par pas de 10 %, mémorisé ; l'adresse IP de la carte et le code des réglages s'affichent dessous |
| BOOT, appui court | Émotion suivante |
| BOOT, appui long | Rouvre le réglage Wi-Fi |
| PWR, appui long | Extinction sur batterie |

Après une réponse, le micro reste ouvert quelques secondes pour la suite, sans redire « Hey Nova ». Ce mot n'est pas reconnu pendant que le haut-parleur joue : interrompre au toucher.

La détection de « Hey Nova » se fait sur la carte. Le son n'est envoyé à Google qu'après le réveil, un maintien, ou pendant l'écoute de la suite.

Gemini peut demander une expression : joie, tristesse, surprise, colère, sommeil, confusion. Le regard suit l'inclinaison de la carte. Après environ une minute et demie sans toucher l'écran, le visage ferme les yeux, des « z » montent et la lumière baisse. Un toucher ou un mouvement le réveille avec un bâillement ; « Hey Nova » le fait écouter aussitôt. Les réactions aux gestes sont ignorées pendant une conversation.

L'heure et les phrases échangées ne sont pas affichées. L'heure reste tenue par l'horloge de la carte, puis par le réseau, et Gemini la donne à la demande. Une batterie presque vide est signalée à l'écran.

## Assistant Hermes

Nova peut transmettre une demande à un agent [Hermes](https://hermes-agent.nousresearch.com/docs) : « Hey Nova, demande à Hermes ce que j'ai à faire ». Nova dit « Je regarde », l'écran l'affiche, puis elle dit la réponse. Une demande à la fois, sans mémoire d'une demande à l'autre, avec au plus 75 secondes d'attente.

Côté ordinateur, dans `~/.hermes/.env` : `API_SERVER_ENABLED=true` et `API_SERVER_KEY` (au moins 16 caractères), puis redémarrer la passerelle. La carte n'accepte qu'une adresse en `https`, par exemple un tunnel Cloudflare protégé par Access avec un jeton de service.

Cette API donne la main sur l'agent : avant de l'exposer, lui retirer le terminal et les fichiers (`hermes tools disable --platform api_server terminal file code_execution browser delegation cronjob`).

Dans l'onglet Réglages, bloc « Assistant Hermes » : adresse, clé et, avec Access, Client ID et Client Secret. Les secrets restent sur la carte, sans chiffrement, et la page ne les réaffiche pas ; ils transitent en HTTP sur le réseau de la maison au moment de la saisie. Changer d'adresse oblige à les resaisir. La demande et la réponse passent par Google (Gemini).

## Paramètres

L'onglet Paramètres règle l'écoute (délais, silence de fin de phrase, durée d'une question, sensibilité de « Hey Nova » et à la voix), le son (volume, voix de Nova, durée de la sonnerie), l'écran (veille, luminosité) et l'attente maximale de Hermes. Chaque changement est enregistré aussitôt ; « Valeurs par défaut » les rétablit, sauf le volume.

## Thème de fête

Du 1er décembre au 5 janvier, Nova porte un bonnet sur fond rouge, avec des yeux dorés, des flocons au repos, des étoiles à la place des cœurs, un carillon pour la joie et un ton de fête. Les dix premières minutes de l'année, des feux d'artifice accompagnent « Bonne année ! ». Dans l'onglet Émotions, bloc « Thème de fête » : Automatique, Toujours ou Jamais.

## Code

| Fichier | Rôle |
|---|---|
| `main/main.c`, `main/board.c` | Démarrage, écran, tactile, alimentation |
| `main/voice.c` | Micro, tours de parole, erreurs |
| `main/gemini.c` | Liaison WebSocket avec Gemini Live |
| `main/playback.c` | Lecture de la réponse et interruption |
| `main/wake.c` | Détection de « Hey Nova » |
| `main/face.c` | Visage, animations, gestes tactiles, jauge de volume |
| `main/gestures.c` | Détection de la caresse, des secousses et de la tête en bas |
| `main/net.c` | Wi-Fi et serveur de la page web |
| `main/settings.c` | Réglages enregistrés en flash |
| `main/wifi_list.c` | Liste des réseaux connus |
| `main/update.c` | Mise à jour par Wi-Fi et retour arrière |
| `main/release.c`, `main/version.c` | Recherche et installation d'une release GitHub |
| `main/sound.c` | Sons des émotions |
| `main/festive.c`, `main/theme.c`, `main/art.c` | Dates, choix et dessins du thème de fête |
| `main/alarms.c`, `main/reminder.c` | Minuteurs et alarmes |
| `main/web_page.h` | Contenu et apparence de la page web |
| `main/presence.c` | Veille et réveil |

Toutes les 10 secondes, le journal donne les images par seconde, la SRAM libre, son minimum et le plus grand bloc disponible. Les images ne sont comptées que lorsque l'écran change.

## Prérequis

- ESP-IDF 5.5
- Câble USB-C de données
- Carte Waveshare ESP32-S3-Touch-LCD-1.46
- Une connexion Internet à la première compilation, pour télécharger les composants
- Un réseau Wi-Fi 2,4 GHz
- Une clé API Google AI Studio

## Compiler et flasher

```bash
. ~/esp/esp-idf-v5.5.7/export.sh
idf.py set-target esp32s3
idf.py build
idf.py -p PORT flash monitor
```

Si le flash ne démarre pas, maintenir BOOT, appuyer sur RESET, puis relâcher BOOT.

## Mettre à jour par Wi-Fi

Compiler (`idf.py build`), puis onglet Réglages → Mise à jour : envoyer `build/nova_dot.bin`. La carte redémarre seule.

La nouvelle version s'écrit à côté de l'ancienne. Elle n'est validée que si la page web répond après 30 s ; si la carte plante avant, ou reste 3 minutes sans page, elle revient à la précédente. Éteindre la carte dans les 30 premières secondes annule aussi la mise à jour. Un écran blanc sans plantage n'est pas détecté.

Le câble reste utilisable : `idf.py -p PORT flash` écrit tout et repart sur la version envoyée. Il est obligatoire la première fois, et pour changer les partitions, le bootloader ou le modèle vocal : la page n'envoie que l'application.

Le fichier n'est pas signé : qui connaît le mot de passe de la page peut installer un autre programme. La page est en HTTP, donc à réserver à un réseau de confiance.

## Mise à jour depuis GitHub

Une minute après le démarrage, puis une fois par jour, la carte interroge la dernière release de ce dépôt. Si elle est plus récente, l'écran montre une petite pastille jaune au repos et le numéro sous le volume ; l'onglet Réglages affiche un point, les notes de version et le bouton « Installer ». Rien ne s'installe sans ce bouton. Le bouton « Rechercher une mise à jour » évite d'attendre. Le retour arrière décrit plus haut s'applique aussi.

Publier une version :

1. Augmenter `PROJECT_VER` dans `CMakeLists.txt` (ex. `1.2.0`), puis `idf.py build`.
2. Créer une release avec le tag `v1.2.0` et y joindre `build/nova_dot.bin`, sans le renommer. Les brouillons et pré-versions sont ignorés.

```bash
gh release create v1.2.0 build/nova_dot.bin --title "Nova 1.2.0" --notes "Ce qui change"
```

La clé Gemini et le Wi-Fi sont saisis depuis la page et restent sur la carte : ils ne font pas partie du fichier publié. Le firmware n'est pas signé : le compte GitHub qui publie les releases doit être protégé par la double authentification. Dans un dépôt copié, changer `REPO` dans `main/release.c`.

## Tests

La logique indépendante de la carte se teste sur le Mac :

```bash
cc -Imain test/test_gestures.c main/gestures.c -o /tmp/test_gestures && /tmp/test_gestures
cc -Imain test/test_alarms.c main/alarms.c -o /tmp/test_alarms && /tmp/test_alarms
cc -Imain test/test_sound.c main/sound.c -lm -o /tmp/test_sound && /tmp/test_sound
cc -Imain test/test_wifi_list.c main/wifi_list.c -o /tmp/test_wifi_list && /tmp/test_wifi_list
cc -Imain test/test_version.c main/version.c -o /tmp/test_version && /tmp/test_version
cc -Imain test/test_festive.c main/festive.c -o /tmp/test_festive && /tmp/test_festive
cc -Imain test/test_prefs.c main/prefs.c -o /tmp/test_prefs && /tmp/test_prefs
cc -Imain -I$IDF_PATH/components/json/cJSON test/test_hermes_proto.c main/hermes_proto.c $IDF_PATH/components/json/cJSON/cJSON.c -o /tmp/test_hermes && /tmp/test_hermes
```
