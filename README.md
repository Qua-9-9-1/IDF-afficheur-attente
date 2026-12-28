# IDF Afficheur Attente

Afficheur miniature des temps d'attente des transports d'Île-de-France (métro, RER,
Transilien, tram, bus) reproduisant les panneaux officiels, sous forme d'application
native pour le firmware [Bruce](https://github.com/pr3y/Bruce) sur **LilyGO T-Embed CC1101**.

Données : API PRIM d'Île-de-France Mobilités.

## Démarrage

```powershell
git clone --recurse-submodules <url> C:\dev\idfm   # chemin court et sans espace (limite Windows de 260 caractères)
.\setup.cmd                  # Python portable + PlatformIO dans .tools\ (rien sur la machine), récupère Bruce
.\sim.cmd -Demo              # simulateur dans le navigateur, sans appareil
.\build.cmd                  # compile le firmware Bruce avec l'app
.\build.cmd -Upload -Port COM5   # flashe la carte branchée en USB (indiquer le port)
```

Les `.cmd` lancent `scripts\*.ps1` avec `-ExecutionPolicy Bypass` pour ce seul lancement :
Windows bloque les scripts `.ps1` par défaut, et on ne modifie pas ce réglage de la machine.

Tous les outils sont installés dans `.tools\` (ignoré par git) ; supprimer ce dossier
désinstalle tout.

Puis copier `sd/idfm/config.example.json` vers `/idfm/config.json` et y renseigner la clé
API PRIM, sur la carte SD **ou, sans carte SD, dans la mémoire interne (LittleFS) via le
WebUI de Bruce**. Les fichiers de lignes/arrêts de `sd/idfm/` vont au même endroit.

Dans Bruce : menu **Others → IDFM Board**.

Procédure complète (build, flash, fichiers, commandes) : [docs/APPAREIL.md](docs/APPAREIL.md).

Voir [CLAUDE.md](CLAUDE.md) pour l'architecture et les conventions, et
[docs/STATUS.md](docs/STATUS.md) pour l'avancement.
