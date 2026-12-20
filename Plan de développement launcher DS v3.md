# Plan de développement : DS Launcher (C++ / SDL3 / libretro)

> **Objectif** : une application PC (Windows) qui détecte les ROMs `.nds` d'un dossier, les affiche dans une interface navigable à la manette, et fait tourner le jeu **dans sa propre fenêtre**. L'émulation est assurée par le cœur libretro **melonDS DS** (une DLL). Le launcher ne réécrit pas d'émulateur : il fournit l'image, le son, les entrées et l'interface. L'écran tactile DS est remplacé par la souris ou par la manette.

*Dernière mise à jour : 17/12/2026 (v0.2)*

---

## 0. État actuel en un coup d'œil

| Phase | Sujet | État |
|---|---|---|
| 0 | Environnement, build, scripts | ✅ Terminé |
| 1 | Cœur libretro + vidéo | ✅ Base fonctionnelle (testée avec un vrai jeu sur Windows) |
| 2 | Audio + cadence | 🟡 Version minimale (asservissement fin à faire) |
| 3 | Entrées + stylet | 🟡 Version minimale (mapping configurable à faire) |
| 4 | Sauvegardes + save states | ⬜ À faire, **prochaine étape conseillée** (avec le menu pause) |
| 5 | Bibliothèque (scan, titres, icônes, cache) | ✅ Terminé |
| 6 | Interface RmlUi | 🟡 Bibliothèque faite ; menu pause et transitions à faire |
| 7 | Réglages + config manette + overlay debug ImGui | ⬜ À faire |
| 8 | Finitions + distribution | ⬜ À faire |

> **Testé** : la v0.1 (lancement direct d'une ROM) a tourné sur Windows avec melonDS DS. La v0.2 (bibliothèque + scènes) a été compilée et testée sous Linux avec de fausses ROMs et un faux cœur libretro. Elle reste **à valider sur Windows avec le vrai cœur**.

---

## 1. Choix techniques

| Besoin | Choix |
|---|---|
| Langage | C++20 |
| Build | CMake + vcpkg (mode manifeste, `builtin-baseline` fixé) + presets |
| Fenêtre, rendu, audio, manettes | SDL3 (+ SDL3_image pour les PNG) |
| Émulation | `melondsds_libretro.dll` chargée dynamiquement (`SDL_LoadObject`) |
| API d'émulation | libretro (`third_party/libretro/libretro.h`) |
| Interface | RmlUi 6.3 (HTML/CSS), avec les backends SDL officiels copiés dans `third_party/rmlui_backends/` |
| Debug / réglages avancés | Dear ImGui (déclaré dans vcpkg, pas encore utilisé) |
| Config / cache | nlohmann-json |

**Conventions** : chaînes et chemins en UTF-8 partout (`std::string`), conversion vers `std::filesystem` via `app/Utf8Path.h` (`toPath` / `fromPath`), compilation MSVC en `/utf-8 /W4`. Commentaires et logs en français.

---

## 2. Compiler et lancer

Prérequis : Visual Studio 2022 ou plus récent avec « Développement Desktop en C++ ». vcpkg est celui de Visual Studio ou un autre désigné par `VCPKG_ROOT`.

```powershell
.\build.bat                              # double-clic : compile (Debug) puis lance
.\build.ps1 -Rom "D:\Jeux\DS\jeu.nds"    # lance directement un jeu (test)
.\build.ps1 -Release                     # version optimisée
.\build.ps1 -NoRun                       # compile seulement
.\build.ps1 -Clean                       # supprime build\ et reconfigure
```

- Le script trouve lui-même CMake et vcpkg (via `vswhere`) et ne configure que si `build\CMakeCache.txt` n'existe pas.
- Après compilation, `cores\` et `assets\` sont copiés à côté de l'exe (`build\Debug\`).
- Au 1er lancement, `settings.json` est créé à côté de l'exe : `romDirectory`, `corePath`, `fullscreen`, `windowWidth`, `windowHeight`.
- Le cœur `melondsds_libretro.dll` se place dans `cores\` (récupéré via RetroArch ou le buildbot libretro). Il n'est pas versionné.

---

## 3. Architecture actuelle

```
ds-launcher/
├── build.ps1 / build.bat         # compilation + lancement
├── CMakeLists.txt, CMakePresets.json, vcpkg.json
├── PLAN.md                       # ce fichier
├── CLAUDE.md                     # contexte pour Claude Code
├── cores/                        # melondsds_libretro.dll (non versionnée)
├── assets/
│   ├── ui/library.rml, library.rcss   # interface de la bibliothèque
│   └── fonts/                    # optionnel : ui-regular.ttf / ui-bold.ttf (sinon Segoe UI)
├── third_party/
│   ├── libretro/libretro.h
│   └── rmlui_backends/           # RmlUi_Platform_SDL.*, RmlUi_Renderer_SDL.* (RmlUi 6.3, MIT)
└── src/
    ├── main.cpp                  # App(basePath).init() puis run(romOptionnelle)
    ├── app/
    │   ├── App.h/.cpp            # fenêtre, renderer, RmlUi, manette, scènes, boucle principale
    │   ├── Scene.h               # interface de scène
    │   ├── Config.h/.cpp         # Paths (dossiers) + Config (settings.json)
    │   └── Utf8Path.h            # conversions UTF-8 <-> std::filesystem
    ├── core/
    │   ├── LibretroCore.h/.cpp   # chargement DLL, callbacks, environment, options du cœur
    │   ├── VideoOutput.h         # texture, échelle entière, letterbox
    │   ├── AudioOutput.h         # SDL_AudioStream (rééchantillonnage SDL)
    │   └── InputMapper.h         # joypad + pointeur (souris / stick droit + R2)
    ├── library/
    │   ├── NdsRom.h/.cpp         # lecture en-tête + banner (titres 6 langues, icône)
    │   └── Library.h/.cpp        # scan récursif, cache JSON, icônes PNG, temps de jeu
    └── ui/
        ├── LibraryScene.h/.cpp   # grille RmlUi, navigation, lancement
        └── GameScene.h/.cpp      # jeu en cours (possède le cœur)
```

**Fichiers générés à côté de l'exe** : `settings.json`, `cache/library.json`, `cache/icons/*.png`, `saves/`, `system/`.

### Boucle principale (`App::run`)
1. `applyPendingScene()` : les changements de scène demandés pendant l'image précédente sont appliqués ici.
2. Événements : l'App gère d'abord quitter, F11, la manette (branchement à chaud) et le redimensionnement. Elle transmet ensuite à RmlUi si `scene->usesUi()`, puis à `scene->handleEvent()`.
3. `scene->update(dt)` : dans le jeu, c'est ici que `core->runFrame()` est appelé.
4. Rendu : `rmlRender->BeginFrame()` (**efface l'écran**), puis `scene->render()`, puis `ui->Render()`, puis `SDL_RenderPresent`.
5. Cadence : `SDL_DelayPrecise` jusqu'à l'image suivante selon `scene->targetFps()` (60 pour l'interface, environ 59,83 pour la DS). Pas de VSync.

### Scènes
- **App** possède `libraryScene_` (permanente) et `gameScene_` (créée à chaque lancement, détruite au retour : la DLL est entièrement déchargée entre deux jeux).
- `App::startGame(path)` et `App::showLibrary(message)` sont **différés**. Si le jeu ne démarre pas, l'App revient à la bibliothèque et affiche un message (toast).

### Libretro (`LibretroCore`)
- Une seule instance à la fois (`s_instance`), car libretro n'a pas de pointeur « user data ».
- Commandes environment gérées : `GET_CAN_DUPE`, `SET_PIXEL_FORMAT` (XRGB8888/RGB565/0RGB1555), `GET_SYSTEM_DIRECTORY`, `GET_SAVE_DIRECTORY`, `GET_LOG_INTERFACE`, `GET_LANGUAGE` (FR), `SET_HW_RENDER` (**refusé**, rendu logiciel forcé), `SET_GEOMETRY`, `SET_SYSTEM_AV_INFO`, `SET_MESSAGE`, options (`GET_CORE_OPTIONS_VERSION`=2, `SET_CORE_OPTIONS[_INTL]`, `SET_CORE_OPTIONS_V2[_INTL]`, `SET_VARIABLES`, `GET_VARIABLE`, `GET_VARIABLE_UPDATE`).
- Toute commande inconnue est **loggée une seule fois** (`[env] commande non gérée : N`).
- `setOption(clé, valeur)` avant `loadCore()` remplace la valeur par défaut annoncée par le cœur.

### Entrées
- **En jeu** : mapping positionnel façon Nintendo (A = bouton droit/EAST, B = bas/SOUTH, X = haut, Y = gauche). Clavier : X/Z/S/A, Q/W, Entrée, Shift droit, flèches.
- **Stylet** : souris (clic gauche), ou stick droit + R2. Conversion vers `RETRO_DEVICE_POINTER` (-0x7fff..0x7fff sur toute l'image du cœur). Le curseur s'affiche pendant 3 s après un mouvement.
- **Bibliothèque** : convention PC (bouton du bas/SOUTH ou Start = jouer, haut/NORTH = actualiser). Navigation avec la croix, le stick gauche ou les flèches, et répétition au maintien (0,35 s puis 0,09 s).
- **Retour à la bibliothèque** : Échap, ou Select + Start.

---

## 4. Détail des phases

### Phase 0 : environnement ✅
- [x] CMake + presets + vcpkg (baseline `e2ed80c4ecc681bdce3db921466e766f11af053a`)
- [x] Scripts `build.ps1` / `build.bat` (détection automatique de CMake et vcpkg)

### Phase 1 : cœur libretro et vidéo ✅
- [x] Chargement DLL, vérification de l'API, ordre d'initialisation correct
- [x] `retro_load_game` (en mémoire si `need_fullpath == false`)
- [x] Environment de base + options du cœur (v0/v1/v2)
- [x] `VideoOutput` : texture recréée si la taille change, pitch respecté, échelle entière, letterbox
- [ ] Lire les logs du vrai cœur et noter les options utiles (disposition des écrans, renderer, mode curseur interne...) dans ce fichier
- [ ] Option pixels nets / lissés et échelle entière / étirée

### Phase 2 : audio et cadence 🟡
- [x] `SDL_AudioStream` à la fréquence du cœur, plafond d'environ 100 ms en file
- [x] Cadence par horloge (`SDL_DelayPrecise`), recalage en cas de gros retard
- [ ] Asservissement dynamique : viser environ 60 ms en file, avec `SDL_SetAudioStreamFrequencyRatio` à ±0,5 %
- [ ] Option VSync, volume, mute, avance rapide

### Phase 3 : entrées et stylet 🟡
- [x] Mapping fixe manette + clavier, branchement à chaud (géré par l'App)
- [x] Stylet souris + stick droit + R2, curseur affiché
- [ ] Mapping configurable (`bindings.json`, profil par GUID de manette)
- [ ] Réglages du stick (zone morte, courbe, vitesse) + bouton précision (L3)
- [ ] Raccourcis : inverser les écrans, changer de disposition, avance rapide
- [ ] Désactiver le curseur joystick interne du cœur s'il existe (conflit)

### Phase 4 : sauvegardes et états ⬜ *(prochaine étape)*
- [ ] Vérifier si melonDS DS écrit lui-même son `.sav` dans `saves/`. Sinon, gérer la SRAM avec `retro_get_memory_data/size(RETRO_MEMORY_SAVE_RAM)`
- [ ] Save states : `retro_serialize_size` / `retro_serialize` / `retro_unserialize`, fichiers `saves/states/<code>.<slot>.state`, écriture dans un fichier temporaire puis renommage
- [ ] Miniature PNG par état (garder la dernière image vidéo)
- [ ] État automatique à la fermeture et proposition « Reprendre »
- [ ] Ajouter dans `LibretroCore` les pointeurs de fonctions manquants (`retro_serialize*`, `retro_get_memory_*`)

### Phase 5 : bibliothèque ✅
- [x] `NdsRom` : code du jeu, titre interne, titres du banner en 6 langues (UTF-16LE → UTF-8), icône 32×32 4 bpp en tuiles, palette BGR555
- [x] Nom affiché : FR → EN → titre interne → nom du fichier. Règle sur les lignes : 3 lignes = nom + sous-titre, la dernière ligne = éditeur
- [x] Scan récursif, ROMs illisibles ignorées, tri naturel insensible à la casse
- [x] Cache `cache/library.json` (clé = chemin + taille + date), écriture atomique
- [x] Icônes en PNG ×4 (128 px, pixels nets) dans `cache/icons/<code>_<hash>.png`
- [x] Temps de jeu et dernière partie enregistrés à chaque session
- [ ] Jaquettes HD optionnelles (`covers/<code>.png`)
- [ ] Tri (récents, plus joués) et favoris

### Phase 6 : interface RmlUi 🟡
- [x] Intégration RmlUi (backends SDL3, police « ui » : `assets/fonts` → Segoe UI → DejaVu)
- [x] Unités `dp` + ratio de densité selon l'échelle d'affichage Windows
- [x] Bibliothèque : en-tête + compteur, grille flex, carte sélectionnée, panneau de détails, aide des touches, message « bibliothèque vide », toast
- [x] Clic = sélection, double-clic = lancer, défilement automatique vers la carte sélectionnée
- [ ] **Menu pause** en overlay (dernière image assombrie) : Reprendre / Sauver l'état / Charger l'état / Disposition / Réinitialiser / Quitter
- [ ] Transitions en fondu (bibliothèque ↔ jeu)
- [ ] Sons d'interface
- [ ] Écran d'accueil au 1er lancement pour choisir le dossier des ROMs (au lieu d'éditer `settings.json`)

### Phase 7 : réglages ⬜
- [ ] Scène Réglages (RmlUi) : dossier ROMs, vidéo, audio, stylet
- [ ] Assignation guidée des touches
- [ ] Overlay ImGui (F1) : options du cœur, fps, niveau audio, logs. Il faudra étendre `registerDefault` pour garder la liste des valeurs possibles

### Phase 8 : finitions ⬜
- [ ] Pause automatique si la manette est débranchée en jeu
- [ ] Logs dans un fichier (`SDL_SetLogOutputFunction`)
- [ ] Version Release sans console, icône `.rc`, dossier distribuable, installeur optionnel

---

## 5. Problèmes connus et points d'attention

| Sujet | Détail |
|---|---|
| `RenderInterface_SDL::BeginFrame()` **efface l'écran** | Il doit être appelé **avant** `scene->render()`, sinon le jeu disparaît (bug déjà corrigé une fois) |
| Fines lignes sur les coins arrondis des cartes | Vues avec le renderer logiciel SDL (test Linux). Probablement absentes avec Direct3D sous Windows : à vérifier |
| Chemins avec accents | Gérés côté launcher (UTF-8). Non vérifié côté cœur melonDS DS (`game.path`) |
| Deux cœurs en même temps | Impossible (`s_instance` unique). La `GameScene` précédente est toujours détruite avant d'en créer une nouvelle |
| Options du cœur | Ne pas coder les clés en dur : les lire dans les logs `[option]` |
| Mapping différent menu / jeu | Menu : SOUTH = valider (convention PC). Jeu : positionnel Nintendo (DS A = EAST). C'est voulu |

---

## 6. Prochaines étapes conseillées (dans l'ordre)

1. **Valider la v0.2 sur Windows** avec le vrai cœur et de vraies ROMs : titres, icônes, lancement, retour, temps de jeu.
2. **Phase 4 + menu pause** : `PauseScene` (ou un overlay dans `GameScene`), puis save states et sauvegardes.
3. **Phase 2** : asservissement audio.
4. **Phase 3** : `bindings.json` + écran d'assignation.
5. Écran d'accueil pour choisir le dossier des ROMs.

---

## 7. Ressources
- `third_party/libretro/libretro.h` (référence de l'API)
- nanoarch (frontend libretro minimal), RetroArch (référence)
- JesseTG/melonds-ds (options du cœur)
- wiki.libsdl.org (SDL3), mikke89.github.io/RmlUiDoc (RmlUi)
