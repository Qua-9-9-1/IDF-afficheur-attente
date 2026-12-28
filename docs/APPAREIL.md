# Tester sur l'appareil (LilyGO T-Embed CC1101)

Pas encore validé sur l'appareil réel (voir `STATUS.md`) : ce guide décrit la procédure prévue,
vérifiée dans le code de l'app et de Bruce.

## 1. Compiler

Le build firmware exige un dépôt à **chemin court et sans espace** (limite Windows de 260
caractères, et le `patch.py` de Bruce ne met pas les chemins entre guillemets) :

```powershell
git clone --recurse-submodules <url> C:\dev\idfm
cd C:\dev\idfm
.\setup.cmd      # une fois : outils dans .tools\
.\build.cmd      # premier build ≈ 20 min, ensuite incrémental
```

Profil PlatformIO : `lilygo-t-embed-cc1101` (modèles CC1101 et CC1101 **Plus** : Bruce gère
le Plus dans le même profil). Un T-Embed **sans** CC1101 utilise un autre profil :
`.\build.cmd -Env lilygo-t-embed` (non testé).

Si un ancien clone a déjà servi au build : vérifier que la jonction `bruce\src\modules\idfm`
pointe bien vers le `app\idfm` du clone courant (`build.ps1` ne la recrée pas si elle existe,
même cassée) ; sinon la supprimer et relancer le build.

## 2. Flasher

⚠ Remplace le firmware actuellement sur l'appareil.

- **Par le script** : brancher en USB, repérer le port COM (Gestionnaire de périphériques), puis
  `.\build.cmd -Upload -Port COM5`. Toujours donner `-Port` : la détection automatique peut se
  tromper de port. Appareil non détecté → maintenir **BOOT** en branchant le câble.
- **À la main** (flasheur web ESP ou esptool) : le build produit
  `bruce\Bruce-lilygo-t-embed-cc1101.bin` (bootloader + partitions + app fusionnés), à écrire à
  l'adresse **`0x0`** : `esptool --chip esp32s3 write_flash 0x0 Bruce-lilygo-t-embed-cc1101.bin`.
- Logs série : `.\build.cmd -Monitor -Port COM5`.

## 3. Fichiers de l'app : carte SD **ou** mémoire interne

L'app lit chaque fichier dans `/idfm/` sur la **carte SD**, sinon dans la **mémoire flash
interne (LittleFS, ≈ 11 Mo)**, au même chemin. **Une carte SD n'est donc pas obligatoire.**

| Fichier | Rôle | Sans ce fichier |
|---|---|---|
| `/idfm/config.json` | clé API PRIM | panneaux en direct impossibles (les **Demos** marchent quand même, sur données fictives) |
| `/idfm/lines.json` | lignes RER, métro, Transilien, tram | lignes intégrées au firmware : RER A–E et métro seulement |
| `/idfm/stops_<id>.json` | arrêts d'une ligne | quelques grandes gares intégrées (RER, métros 1, 4, 14) |
| `/idfm/lines_bus.json`, `/idfm/bus/` | bus (≈ 7 Mo, 1 900 fichiers) | pas de bus |

`config.json` (modèle : `sd/idfm/config.example.json`) :

```json
{ "apiKey": "ta-clé-PRIM", "refreshSeconds": 90 }
```

### Sans carte SD : déposer les fichiers avec le WebUI de Bruce

1. Bruce : **WiFi → Connect to Wifi** (même réseau que le PC).
2. Bruce : **Files → WebUI**, démarrer le WebUI ; l'écran affiche l'adresse IP.
3. Sur le PC, ouvrir `http://<IP>` ; identifiants par défaut **admin / bruce**.
4. Choisir **LittleFS**, créer le dossier `idfm`, puis dedans soit créer le fichier
   `config.json` et coller son contenu, soit envoyer les fichiers de `sd\idfm\`.
5. Arrêter le WebUI (**Files → WebUI → Stop WebUI**) avant de lancer l'app.

Le minimum pour tester l'API en direct est `config.json` seul (RER et métro via les listes
intégrées). Envoyer ~1 900 fichiers de bus par le WebUI n'est pas réaliste : pour le bus sans SD,
générer seulement quelques lignes dans un dossier à part, par ex.
`gen_referential.py --modes RER,METRO,TRANSILIEN,TRAM,BUS --lines A,B,72 --out C:\tmp\idfm`
(`lines.json` ne contiendra alors que ces lignes ; voir `REFERENTIEL.md`).

### Avec carte SD

Copier le contenu de `sd\idfm\` dans `/idfm/` de la carte (FAT32), y ajouter `config.json`.
Les arrêts de bus (`sd\idfm\bus\`, ignorés par git) se génèrent avec
`.tools\python\tools\python.exe scripts\gen_referential.py --modes RER,METRO,TRANSILIEN,TRAM,BUS`.

## 4. Utiliser

- Bruce : **Others → IDFM Board** ; l'app propose la connexion Wi-Fi si besoin.
- Commencer par **Demos** (marche sans clé), puis mode → ligne → arrêt → direction.
- **Molette** = naviguer / faire défiler · **clic** = valider / rafraîchir ·
  **bouton latéral (retour)** = revenir en arrière.

Défauts connus à ce jour (relecture du 2026-12-28, liste dans `STATUS.md`) : retour depuis la
liste des lignes = sortie de l'app ; un appui pendant un chargement peut être ignoré ; l'écran
du panneau s'assombrit puis s'éteint (veille de Bruce, une touche le rallume).
