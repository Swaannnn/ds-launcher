# CLAUDE.md : contexte du projet DS Launcher

Ce fichier est lu automatiquement par Claude Code. **Lis aussi `PLAN.md`** : il contient l'architecture détaillée, l'état de chaque phase et la liste des prochaines étapes.

## Le projet en bref
Launcher PC (Windows) pour jeux Nintendo DS dont l'utilisateur possède les ROMs. C'est un **frontend libretro** écrit en C++20 : il charge le cœur `melondsds_libretro.dll` (melonDS DS) et affiche le jeu **dans sa propre fenêtre**. On ne réécrit pas d'émulateur. Pas d'écran tactile : le stylet DS passe par la souris ou par le stick droit + R2.

Stack : C++20, CMake + vcpkg (manifeste, `builtin-baseline` fixé), SDL3, SDL3_image, RmlUi 6.3 (backends SDL copiés dans `third_party/rmlui_backends/`), nlohmann-json. (Dear ImGui n'est pas utilisé : la fenêtre de debug a été abandonnée.)

## Compiler / lancer
- `.\build.ps1` (ou double-clic sur `build.bat`) : compile en Debug puis lance. Options : `-Rom <chemin.nds>`, `-Release`, `-NoRun`, `-Clean`.
- Exécutable : `build\Debug\ds-launcher.exe [rom.nds]`. Sans argument, il ouvre la bibliothèque.
- `cores\` et `assets\` sont copiés à côté de l'exe après chaque build. **Modifier les fichiers dans `assets\` à la racine**, jamais dans `build\`.
- Config utilisateur : `build\Debug\settings.json` (créé au 1er lancement).
- Logs : console en Debug ; la Release n'a **pas de console**, tout est dans `build\Release\logs\ds-launcher.log` (aussi écrit en Debug).
- CI : `.github/workflows/release.yml` publie la release `v<version>` (zip de `package.ps1`) à chaque push sur `main` ; une version déjà publiée est remplacée. Changer `kAppVersion` pour en créer une nouvelle.
- `.\package.ps1` (option `-NoBuild`) : compile en Release et prépare `dist\DS-Launcher-<version>\` + `.zip`. Version unique : `src/app/Version.h`. Texte pour l'utilisateur final : `res/LISEZMOI.txt`.
- Après avoir ajouté un fichier `.cpp`, l'ajouter à `add_executable` dans `CMakeLists.txt`.
- Après avoir ajouté une dépendance dans `vcpkg.json`, ajouter aussi `find_package` + `target_link_libraries`.

## Architecture (résumé)
- `src/app/App` : fenêtre, renderer, RmlUi, manette, boucle principale, scènes. Changements de scène **différés** via `startGame(path)` / `showLibrary(message)`.
- `src/app/Scene.h` : interface `onEnter / onExit / handleEvent / update / render / usesUi / targetFps`.
- `src/ui/LibraryScene` : grille RmlUi (`assets/ui/library.rml` + `.rcss`).
- `src/ui/GameScene` : possède `LibretroCore`, `VideoOutput`, `AudioOutput` et `InputMapper`. Elle est créée à chaque lancement et détruite au retour (DLL déchargée).
- `src/core/LibretroCore` : DLL + callbacks + environment + options du cœur.
- `src/library/NdsRom` (lecture en-tête/banner) et `Library` (scan, cache `cache/library.json`, icônes PNG, temps de jeu).

## Règles à respecter
- **Langue** : commentaires, logs (`SDL_Log`) et textes d'interface en **français**.
- **UTF-8 partout** : chemins en `std::string` UTF-8. Pour `std::filesystem`, toujours passer par `toPath()` / `fromPath()` (`src/app/Utf8Path.h`), jamais `u8path` ni `path(std::string)` directement.
- **Ordre de rendu** : `rmlRender_->BeginFrame()` efface l'écran. Il doit rester **avant** `scene->render()`.
- **libretro** : une seule instance de `LibretroCore` à la fois. Les `const char*` renvoyés au cœur doivent pointer vers des `std::string` membres. Toujours `retro_unload_game()` avant destruction (fait dans le destructeur). Ne jamais coder en dur les clés d'options du cœur : les lire dans les logs `[option]`.
- **Rendu matériel refusé** (`SET_HW_RENDER` → false) : on reste en rendu logiciel.
- **Entrées** : disposition DS **partout** (jeu, bibliothèque, menus) : A = `SDL_GAMEPAD_BUTTON_EAST` = valider, B = `SOUTH` = retour, X = `NORTH`, Y = `WEST`.
- **RmlUi** : pas de feuille de style par défaut (`div { display: block; }` est déclaré dans le rcss). Unités en `dp`. Police : famille `ui`. Toujours échapper le texte inséré en RML (`escapeRml`, dans `src/ui/UiText.h`). Chemins d'images : uniquement `[A-Za-z0-9_-]`. Ne jamais appeler `Rml::ReleaseTextures()` (images non rechargées) : pour changer une image, changer son nom de fichier. Les messages RmlUi s'affichent dans la console (`[rmlui]`).
- Écritures de fichiers importants (cache, états) : fichier temporaire puis renommage.
- Code compilé en `/W4` : ne pas introduire de nouveaux warnings.
- Garder le style existant : classes simples, RAII, pas d'exceptions dans la boucle de jeu, petites fonctions commentées.

## Façon de travailler avec moi
- Je développe ce projet pour apprendre et je veux comprendre ce qui est fait : **explique brièvement chaque changement** (quoi et pourquoi), en français.
- Avance **par petites étapes compilables** et donne-moi la commande pour tester.
- Après chaque étape terminée, **mets à jour `PLAN.md`** : cases cochées, tableau d'état, problèmes connus, prochaines étapes.
- En cas de doute sur le comportement du cœur, ajoute un log plutôt que de deviner.

## État actuel (v0.24)
Fait : toutes les phases 0 à 8 (sauf le mapping configurable, reporté en v2). Build + scripts, cœur libretro, vidéo (l'image remplit l'écran, pixels nets `SDL_SCALEMODE_PIXELART`, sans option), audio asservi (`AudioOutput` : réserve ~60 ms, vitesse ±0,5 %), entrées en disposition DS, plusieurs manettes. **Bibliothèque** (`LibraryScene`) : titres FR, icônes ou **jaquettes** (`covers/<code>.png`), temps de jeu, **favoris** (Y / F, toujours en tête), **tri** (Select / T : A–Z, Récents, Plus joués ; ordre d'affichage `order_` séparé de la bibliothèque), colonne « Sauvegarde » (miniature + date). **Menu pause** (`assets/ui/game.rml`) : Reprendre / Sauvegarder / Volume / Écrans / Sauvegarder et quitter ; une seule sauvegarde par jeu (`SaveManager`, `save.state`), chargée au lancement. **Disposition des écrans** (`src/core/ScreenLayout.h`, 4 choix, par jeu dans `library.json` ou par défaut dans les Réglages) ; la zone tactile du stick suit la disposition (`touchAreaFor`, `InputMapper::setTouchArea`). Stylet : curseur dessiné par le launcher (celui du cœur coupé), stick droit + R2, L2 = précision. **Réglages** (`SettingsPanel`) : volume, sons de l'interface, disposition des écrans, plein écran, lancer avec Windows (`Autostart`, registre `HKCU\...\Run`), dossier des ROMs, dossier des jaquettes, actualiser ; version affichée. **Fondu au noir** entre scènes (`App::updateFade/drawFade`, dessiné après `EndFrame`). **Sons d'interface** synthétisés (`src/app/UiSounds.h`, flux séparé, remplaçables par `assets/sounds/*.wav`). Erreurs claires au lancement d'un jeu (toast rouge), pause automatique si la manette active est débranchée (`Scene::onGamepadLost`). Logs dans `logs/ds-launcher.log` (`FileLog.h`, rotation 3 fichiers), Release sans console, icône (`res/`), `package.ps1` + `LISEZMOI.txt`, repli sur `cores\` si le cœur enregistré a disparu. **Statut Discord** (`src/app/DiscordPresence.*`, tube nommé local, fil séparé, `GameScene::onEnter/onExit`) ; identifiant de l'application dans `kDiscordAppId`. Disposition « Paysage » (`rotate-left`) : le cœur demande la rotation (`SET_ROTATION`), faite par `VideoOutput`, qui expose la taille **affichée** (tournée) au reste du code. **Parties à deux** (v0.22) : `src/net/NetSession.*` transporte en UDP (port 55440) les paquets du sans-fil DS que le cœur confie au launcher (netpacket, commande 78) ; hôte = id 0, invité = id 1 ; MAC tirée du pseudo (`melonds_mac_address_mode = from-username` + `GET_USERNAME`). Panneau « Jouer à deux » (`src/ui/NetplayPanel.*`, `assets/ui/netplay.rml`, v0.23) ouvert par R / D, refait en v0.24 : champ pseudo, carte « Créer la partie » (adresses du PC, `localAddresses()`, A = copier), carte « Rejoindre un ami » (adresse au clavier, Ctrl+V), navigation 2D ; aussi en ligne de commande : `--heberger`, `--rejoindre=ip`, `--nom=`, `--fenetre`. Bouton seulement pour les jeux de `assets/multiplayer.json` (`MultiplayerGames.h`, seul NSMB testé). En partie à deux, le menu **ne met pas en pause** (l'autre console se figerait) : le cœur tourne, entrées à zéro. Licence GPL-3 dans `res/licences/` (copiée par `package.ps1`). Testé sur deux PC du même réseau ; reste le test à distance (Tailscale).
RmlUi : écouter `Mousemove` (pas `Mouseover`) ; pas de texte directement dans un conteneur `display: flex` ; police de secours `seguisym.ttf` pour ★.
À faire : tests à la manette (stick dans chaque disposition, R2/L2, pause au débranchement), écoute des sons, puis refonte visuelle (couleurs) plus tard, puis v2 (mapping configurable), puis v3 (jeux 3DS : second cœur + rendu matériel, détail dans `PLAN.md` ; ne pas commencer avant). **Abandonnés** (ne pas reproposer) : avance rapide, VSync, assignation guidée des boutons, fenêtre de debug, options pixels lissés / échelle entière, sauvegarde en fermant la fenêtre. Ne jamais jeter de son dans `AudioOutput::push` (cause de clics) : passer par l'asservissement. Détails dans `PLAN.md`.
Tests : ne jamais écraser les états de l'utilisateur (`build/Debug/saves/states/`) : les copier avant un test et les restaurer après. Ne lancer qu'**une seule instance** à la fois et toujours la fermer à la fin du test (une instance oubliée reste ouverte en plein écran devant l'utilisateur). Tester de préférence avec la version Release (réglages et sauvegardes séparés) et garder les tests qui prennent le premier plan courts : l'utilisateur se sert de son PC pendant ce temps. La Release n'a pas de console : lire `build/Release/logs/ds-launcher.log`. Touches simulées (`keybd_event`) : passer le scancode `MapVirtualKey(vk, 0)`, plus le drapeau « étendu » pour les flèches, sinon SDL les ignore. Scripts PowerShell de test : enregistrer en UTF-8 **avec BOM** (accents), passer les tableaux par `-Command "& 'script' -P 1,2"` (pas `-File`), et prévoir un garde-fou qui tue l'instance lancée au bout de quelques secondes. Ne pas toucher au registre « Lancer avec Windows » sans le remettre dans son état d'origine. Tests à deux : deux **copies** de la Release dans le scratchpad (réglages et sauvegardes séparés), hôte lancé avec `--heberger=127.0.0.1` (pas de question du pare-feu), `--fenetre` ; fermer les deux à la fin.
