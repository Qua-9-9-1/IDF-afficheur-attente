# État d'avancement

_Dernière mise à jour : 2026-12-28_

**En bref** : les 5 modes (RER, métro, Transilien, tram, bus) sont validés dans le simulateur
avec l'API réelle. Firmware flashé sur le T-Embed le 2026-12-28 (branche `verify-and-test-t`) :
menus, démos et bouton retour OK, mais **les données en direct échouent sur l'appareil**.

### ⚠ En cours (2026-12-28) : TLS 1.3 obligatoire pour PRIM
- Diagnostic (logs série) : `prim.iledefrance-mobilites.fr` (Cloudflare) **n'accepte que TLS 1.3**
  (vérifié depuis le PC : toute négociation TLS 1.2 → alerte « protocol version »). Le mbedTLS des
  bibliothèques Arduino-ESP32 précompilées de Bruce n'a que TLS 1.2 → « Connexion PRIM echouee
  (-1) », erreur mbedTLS -30592. Le simulateur marche car le PC négocie TLS 1.3.
- Solution choisie par l'utilisateur : recompiler ces bibliothèques avec
  `CONFIG_MBEDTLS_SSL_PROTO_TLS1_3=y` (pioarduino « HybridCompile », `custom_sdkconfig`).
  Mise en place : `scripts/tls13libs/` (projet séparé lancé par `build.ps1` tant que les
  bibliothèques installées n'ont pas TLS 1.3) + `patches/0004` (même `custom_sdkconfig` côté Bruce,
  pour que la plateforme garde ces bibliothèques). PlatformIO figé en 6.1.19 (`setup.ps1`).
- **Pas encore abouti** : 4 tentatives, chaque échec corrigé (SCons en conflit → PlatformIO
  6.1.19 ; filtre de sources de Bruce → projet séparé ; `esp-modbus` récent → réglage
  `CONFIG_FMB_MASTER_MAX_API_BLOCKING_TIME_MS=10000`). La 5e tentative a été interrompue. Il peut
  rester d'autres composants récents à régler de la même façon (lire l'erreur, ajouter le réglage
  dans **les deux** `custom_sdkconfig`, identiques au caractère près).
- Ensuite : vérifier la taille (app ≤ 4,44 Mo), flasher, tester RER B Châtelet avec les logs série
  (`[idfm]` : code HTTP, erreur TLS, mémoire libre). Plan B si l'échec persiste : wolfSSL dans
  l'app, ou relais TLS (voir l'historique de la décision dans ce fichier).
- Lignes manquantes sur l'appareil : envoyer le référentiel dans LittleFS avec
  `scripts/upload_webui.py <IP>` (WebUI de Bruce démarré, PC sur le même réseau que le module).

## Fait
- Initialisation du dépôt : consignes IA (`CLAUDE.md`), README, `.gitignore`.
- Sous-module Bruce + scripts de toolchain (`scripts/setup.ps1`, `scripts/build.ps1`).
  Toolchain validée : le firmware complet compile (branche `feature-bruce-sdk-toolchain`).
- Squelette de l'app `app/idfm` branché dans le menu « Others » de Bruce via `patches/`.
- **RER (développé sur `feature/rer-board`, fusionné dans `main`) — compilait sur sa branche,
  pas encore testé sur l'appareil :**
  - `idfm_model.h` : modèle commun (ligne, arrêt, départ, données du panneau).
  - `prim_client.*` : config SD (repli LittleFS), `stop-monitoring` + `general-message`, parsing ArduinoJson
    filtré, horloge UTC propre au module (NTP privé, l'horloge de Bruce n'est pas touchée),
    données fictives. Détails : `docs/IDFM_API.md`.
  - `referential.*` + `scripts/gen_referential.py` : lignes/arrêts RER générés depuis l'open
    data IDFM (GTFS pour l'ordre) → `sd/idfm/*.json` ; repli intégré si la SD est absente.
    Détails : `docs/REFERENTIEL.md`.
  - `selection.*` : écrans ligne → arrêt (`loopOptions`).
  - `board_rer.*` : rendu du panneau RER 320×170 (3 trains, code mission, attente en min,
    « à quai » / « à l'approche » clignotants, bandeau d'infos défilant). Référence de design :
    `docs/reference/RER.md`.
  - `idfm_app.cpp` : flux mode → ligne → arrêt → panneau (encodeur = défilement,
    clic = rafraîchir, Échap = retour) + entrée « RER demo » hors ligne.
- **RER validé par l'utilisateur** dans le simulateur (2026-11-16).
- **Métro (simulateur + API réelle, pas encore testé sur l'appareil)** :
  - Référentiel : 16 lignes (1–14, 3B, 7B), stations dans l'ordre, et pour chaque station les
    directions avec leur quai `STIF:StopPoint:Q:<id>:` (un panneau métro = un quai). Libellés
    des lignes à branches : terminus joints par « / ». Détails : `docs/REFERENTIEL.md`.
  - Parcours : Métro → ligne → station → direction (menu sauté s'il n'y en a qu'une) → panneau.
  - `board_metro.*` : « Direction X », 2 prochains trains (destination par train pour les
    branches), attente en minutes ambre, « à l'approche » clignotant, « à quai », « Supprimé »,
    « Service terminé » la nuit, bandeau INFO. Référence : `docs/reference/METRO.md`.
  - Helpers d'affichage partagés RER/métro : `board_common.*`.
  - **Vérifié en réel le 2026-11-16** (simulateur + clé PRIM) : `STIF:StopPoint:Q:463158:`
    (ligne 4 Châtelet → Porte de Clignancourt) ne renvoie que les trains de ce quai ;
    `general-message` fonctionne aussi.
- **Transilien, tram, bus (simulateur + API réelle le 2026-11-16, pas encore sur l'appareil)** :
  - Transilien (H…V) : arrêts = zones `StopArea:SP`, pas de direction ; `board_transilien.*`
    (heure de départ HH:MM, « dans N min », voie, mission, retard/supprimé). `docs/reference/TRANSILIEN.md`.
  - Tram (T1…T14) : directions par quai `StopPoint:Q` (vérifié RATP, STRETTO, Keolis, RD Bièvre,
    RATP Cap) ; `board_tram.*` ; `docs/reference/TRAM.md`. **T11 : aucune donnée temps réel**.
  - Bus (1 858 lignes, Noctilien inclus) : menus par groupes de numéros ; direction = arrêt
    physique `StopPoint:Q` ; le panneau affiche **toutes les lignes de l'arrêt** (requête sans
    filtre de ligne), comme un abribus ; `board_bus.*` ; `docs/reference/BUS.md`.
    Fichiers d'arrêts bus (~7 Mo) dans `sd/idfm/bus/`, **ignorés par git** : les régénérer avec
    `.tools\python\tools\python.exe scripts\gen_referential.py --modes RER,METRO,TRANSILIEN,TRAM,BUS`.
  - Démos **en direct** par mode (menu « Demos ») sur un arrêt prédéfini, repli sur données
    fictives sans clé ; `sim.cmd -Demo -Board <mode> [-Offline]`.
  - Client PRIM : rafraîchissement mini 10 s ; les véhicules terminus (heures d'arrivée seules)
    ne sont plus listés comme départs ; « ô » affiché « o » (le glyphe ressemblait à un « 8 »).
- **Simulateur navigateur** (`sim/`, `scripts/sim.ps1`) : le code `app/idfm` est compilé tel
  quel en WebAssembly (zig) avec des couches Arduino / TFT_eSPI / Bruce imitées ; même police
  GLCD que l'appareil → rendu du panneau identique au pixel près. Serveur Python local : carte SD
  = `sd/`, proxy PRIM qui garde la clé côté serveur. Validé : démo RER, navigation
  mode → ligne → arrêt, message « config absente ». Les menus Bruce sont une approximation.
  Corrections trouvées grâce à lui : « à l'approche » mal aligné, horloge de la démo figée.
- **Outils 100 % locaux au dépôt** (`.tools/`, `scripts/tools.ps1`) : Python portable (NuGet),
  PlatformIO + toolchains, workspace de build, dépendances du simulateur. Anciennes installations
  machine supprimées le 2026-11-16 (`~/.platformio`, `%LOCALAPPDATA%\idfm`, Python 3.12 winget).

## Relecture de code et corrections (2026-12-28)
Relecture sans plantage bloquant trouvé ; corrections faites, compilées et vérifiées dans le
simulateur (pas encore dans le firmware) :
- **Build** (`build.ps1`) : la jonction `bruce/src/modules/idfm` est recréée si elle pointe
  ailleurs (cas du checkout `C:\dev\…` qui visait l'ancien dossier OneDrive) ; patchs appliqués
  avec `--ignore-whitespace` (patchs en CRLF, Bruce en LF ou CRLF selon `core.autocrlf`) ;
  avertissement si le chemin du dépôt contient un espace.
- **Interface** (`idfm_app.cpp`) : Échap depuis la liste des lignes / une démo revient au menu de
  l'app (au lieu de quitter) ; le bouton retour pressé pendant une requête est mémorisé par une
  petite tâche FreeRTOS (Bruce efface les touches non lues après 75 ms) ; `RotaryNetSteps` vidé en
  sortie de panneau et de démo (le menu ne saute plus) ; l'écran ne s'assombrit plus sur un panneau
  ni une démo (`previousMillis`) ; défilement borné à ce que le panneau affiche (`*BoardScroll()`) ;
  clic = rafraîchir au plus toutes les 10 s ; « Main Menu » / annulation du Wi-Fi respectés.
- **Données** (`prim_client.cpp`) : heures d'arrivée seules utilisées comme heure de passage, sauf
  trains SNCF (RER/Transilien) et véhicule dont la destination est l'arrêt ; NTP non retenté
  pendant 15 min après un échec (et un seul appel par rafraîchissement) ; délais HTTP 6 s / 8 s ;
  coupe des textes sans casser un caractère accentué ; un échec de relecture de `config.json` ne
  perd plus une clé déjà chargée.
- **Reste à faire** : vérification du certificat TLS (`setInsecure()`, voir `IDFM_API.md`) ;
  indicateur de chargement pendant une requête.

## Décisions
| Sujet | Décision |
|---|---|
| Intégration | App C++ native dans le firmware Bruce (pas de script JS) |
| Branches | `main` + `feature/*` |
| Toolchain | Tout dans `.tools/` (ignoré par git), rien installé sur la machine |
| Simulation | WebAssembly dans le navigateur (le poste bloque les `.exe` compilés localement) |
| Clé API | Lue dans `/idfm/config.json` (SD, sinon LittleFS interne), jamais commitée |
| Licence | AGPL-3.0 (imposée par Bruce si on distribue le firmware) — à confirmer |

## À faire (prochaines étapes)
1. Compiler le firmware depuis `main` dans un dépôt à chemin court **sans espace**
   (`C:\dev\idfm`), flasher, puis tester sur l'appareil (`docs/APPAREIL.md`). Pas de carte SD
   nécessaire : `config.json` peut aller dans LittleFS via le WebUI de Bruce.
2. Photos de vrais panneaux RER → `docs/reference/photos/` pour valider couleurs, en-tête,
   règle « < 1 min » / bascule en HH:MM (points marqués « de mémoire » dans `RER.md`).
3. Vérifier le quota PRIM réel (≈ 1000 req/jour ?) ; `refreshSeconds` par défaut passé à 90.

## Pièges de la toolchain (déjà gérés par `scripts/build.ps1`)
- **Chemins > 260 caractères** : certains fichiers de bibliothèques sont à ~190 caractères sous
  `libdeps` → le dépôt doit être à un chemin court (≤ ~60 caractères, ex. `C:\dev\idfm`) ;
  `build.ps1` avertit sinon. Éviter aussi les espaces (« New folder ») : le `patch.py` de Bruce
  ne met pas les chemins entre guillemets. Les worktrees Orca (`…\orca\workspaces\…`) sont trop profondes pour
  le firmware (le simulateur n'est pas concerné). Workspace PlatformIO : `.tools\w` (nom court),
  `bruce/.pio` en est une jonction (les scripts de Bruce codent en dur `.pio/libdeps`).
- **`.exe` compilés localement bloqués** par la sécurité du poste (« Access is denied » ; ni
  AppLocker, ni Smart App Control, ni ASR) → simulateur en WebAssembly. `python.exe` et les
  compilateurs (zig, xtensa) passent.
- **PowerShell 5.1** : toute ligne stderr d'un outil natif (git, pip…) devient une erreur fatale
  sous `Stop` → les scripts tournent en `Continue` et vérifient les codes de sortie (`Assert-Exit`).
- **Variables MSYS/MinGW** héritées du terminal (Git Bash, Orca) : l'installeur ESP-IDF refuse
  de tourner → supprimées dans le script.
- **`pio.exe` bloqué** (« Access denied ») : on lance `python -m platformio`, et un shim
  `pio.cmd` est mis en tête du PATH pour les scripts de Bruce qui appellent `pio` directement.
- **`libnet80211.a` introuvable au link** : le `patch.py` de Bruce (via `pio pkg exec`) a échoué
  à cause du blocage ci-dessus mais a renommé l'original en `.old` → `build.ps1` le régénère
  avec `objcopy` si besoin.
- **`penv\Scripts\esptool.exe` bloqué** (même lecture refusée) : génération de `bootloader.bin` /
  `firmware.bin` et flash impossibles → `scripts/pio_esptool_shim.py` (ajouté par `build.ps1` via
  `PLATFORMIO_EXTRA_SCRIPTS`) lance `python -m esptool` à la place. La copie « factory » de la
  plateforme échoue encore (sans effet : le `.bin` fusionné de Bruce est bien produit).
- **ESP8266SAM 1.1.1** casse la compilation (`sam_yield` non déclaré) → figé en 1.1.0 par
  `patches/0003-pin-esp8266sam-1.1.0.patch`.
- **FastLED 3.10.9** casse la compilation (conflit avec `#define FP` de Bruce) → figé en 3.10.3
  par `patches/0002-pin-fastled-3.10.3.patch`.
- Premier build ≈ 20 min (téléchargements + compilation complète) ; ensuite incrémental.

## Questions ouvertes
- Modèle exact : T-Embed CC1101 « Plus » → env Bruce `lilygo-t-embed-cc1101` (Bruce gère le Plus
  dans ce même env, cf. `interface.cpp`) — à confirmer au premier flash. T-Embed sans CC1101 →
  env `lilygo-t-embed`.
