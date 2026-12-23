# Plan de développement : launcher DS avec émulation intégrée (C++ / SDL3)

> **Objectif** : une application PC unique (Windows) qui détecte les ROMs `.nds` d'un dossier, les affiche dans une interface navigable à la manette, et fait tourner le jeu **dans sa propre fenêtre**, sans fenêtre d'émulateur séparée. L'écran tactile de la DS est remplacé par la souris ou par la manette.

## Avancement

- [x] Phase 0 : environnement + script `build.ps1` / `build.bat`
- [~] Phase 1 : cœur libretro + vidéo ; affichage adapté à chaque écran (v0.10)
- [x] Phase 2 : audio asservi (v0.9). VSync : pas nécessaire. Avance rapide : abandonnée
- [x] Phase 3 : entrées (disposition DS, stick gauche), stylet et curseur (v0.12) ; mapping configurable reporté en **v2**
- [x] Phase 4 : une sauvegarde par jeu, chargée au lancement, menu pause (v0.4 → v0.7)
- [x] Phase 5 : bibliothèque (scan, titre FR, icône, cache, temps de jeu), favoris et jaquettes (v0.15)
- [x] Phase 6 : interface RmlUi — grille, navigation manette/clavier/souris, lancement, retour, menu pause, disposition des écrans (v0.14), tri (v0.15), fondu et sons (v0.16) (couleurs et refonte visuelle : plus tard)
- [x] Phase 7 : choix du dossier de ROMs (v0.3), **écran Réglages** (v0.11) ; pas d'assignation guidée des boutons ni de fenêtre de debug (abandonnées)
- [x] Phase 8 : messages d'erreur, pause si manette débranchée (v0.17), logs dans un fichier, Release sans console, icône (v0.18), lancer avec Windows, dossier distribuable (v0.19)
- [x] Hors phases : statut Discord (v0.20)
- [~] Hors phases : **parties à deux** (sans-fil local DS par le réseau) : moteur (v0.22), panneau « Jouer à deux » (v0.23, refait en v0.24), liste des jeux compatibles et menu sans pause (v0.24)  ; testé sur un PC puis sur deux PC du même réseau (par toi). **Même réseau seulement** : jeu par Internet abandonné le 23/12/2026

### Décisions du 18/12/2026 et ordre de travail
1. **v0.10** : affichage adapté à chaque écran (remplir l'écran, pixels nets sans irrégularités), réglages `smoothVideo` / `integerScale`.
2. **Écran Réglages** dans la bibliothèque (phase 7) : volume, affichage, options.
3. **Curseur et tactile** (phase 3) : curseur plus lisible, gestion globale du stylet.
4. Hors phases : miniature de la sauvegarde dans la bibliothèque (fait en v0.13 ; sauvegarde en fermant la fenêtre : abandonnée).
5. Bibliothèque (phases 5 et 6) : favoris, jaquettes, tri, fondu au noir, sons, disposition des écrans.
6. Phase 8 : finitions et distribution.
- **Abandonné** : avance rapide, VSync, assignation guidée des boutons, fenêtre de debug ImGui, options pixels lissés / échelle entière, sauvegarde en fermant la fenêtre, jeu à deux par Internet (adresse publique, Tailscale, port ouvert sur la box : retiré le 23/12/2026, trop lent au-delà de ~12 ms de délai).
- **Reporté en v2** : mapping configurable (`bindings.json`).
- **Reporté en v3** : jeux 3DS (décision du 19/12/2026).

### v0.3 (en cours)

| Élément | État |
|---|---|
| Choix du dossier de ROMs (F2 / Select / bouton « Dossier » de l'en-tête) | ✅ codé, compile ; **à tester** |
| Temps de jeu conservé si la ROM change de dossier (historique dans `library.json`) | ✅ codé ; **à tester** |
| Plusieurs manettes : la dernière utilisée devient active | ✅ codé ; **à tester** |
| « Actualiser » (F5 / Y / bouton de l'en-tête) relit `romDirectory` dans settings.json puis rescanne | ✅ codé ; **à tester** |
| Build Debug v0.3 : 0 warning, démarrage vérifié (manette Xbox détectée, 2 jeux dans `D:/DS/roms`) | ✅ |

### v0.4 : menu pause et save states

| Élément | État |
|---|---|
| `LibretroCore::serialize / unserialize` (`retro_serialize*`) | ✅ testé avec NSMB : état de ~18 Mo, rechargé sans crash |
| `SaveManager` : `saves/states/<code>_<nom ROM>/<slot>.state` + miniature `<slot>-<horodatage>.png`, écriture temporaire puis renommage | ✅ testé |
| État **Auto** (emplacement 0) écrit en quittant le jeu (menu, Échap ou fermeture de la fenêtre) | ✅ testé |
| Menu pause RmlUi (`assets/ui/game.rml`) : Reprendre / Sauvegarder / Charger / Réinitialiser / Quitter, emplacement Auto + 1 à 4 avec miniature et date | ✅ testé au clavier (captures) ; **à tester à la manette** |
| Message temporaire en jeu (« Emplacement 1 sauvegardé »...) | ✅ testé |
| Raccourcis en jeu : F2 sauver, F4 charger, F6 / F7 emplacement | ✅ codé |
| Boutons bloqués après la fermeture du menu jusqu'au relâchement (le A du menu n'arrive pas au jeu) | ✅ codé ; **à tester** |
| Messages RmlUi visibles dans la console (`[rmlui][attention] ...`) | ✅ |
| **Correctif** : SDL3_image compilé sans PNG (fonctionnalité `png` absente de vcpkg.json) → les icônes de la bibliothèque n'avaient jamais pu s'afficher | ✅ corrigé, icônes visibles |
| `NavRepeat` (navigation avec répétition) partagé entre bibliothèque et menu pause ; `UiText.h` (`escapeRml`, dates) | ✅ |

### v0.5 : volume et reprise

| Élément | État |
|---|---|
| Ligne **Volume** dans le menu pause : ←/→ par pas de 10 %, A = couper / rétablir, flèches cliquables ; enregistré dans `settings.json` (`volume`) | ✅ testé (80 %, Muet, 100 %) |
| `AudioOutput::setVolume` : gain SDL (`SDL_SetAudioStreamGain`), courbe au carré (plus naturelle à l'oreille) | ✅ |
| Bibliothèque : si le jeu a un état Auto, fenêtre « Reprendre la partie ? » (miniature, date) → Reprendre / Démarrer normalement, B = annuler | ✅ testé : la reprise ramène bien au point quitté |
| L'état Auto est chargé après la 1re image (cœur complètement démarré) | ✅ |
| Au lancement du jeu, les boutons sont bloqués jusqu'au relâchement (le A qui lance n'arrive pas au jeu) | ✅ codé |

### v0.6 : une sauvegarde par jeu, menu pause revu, boutons DS

| Élément | État |
|---|---|
| **Une seule sauvegarde par jeu** (`saves/states/<dossier>/save.state` + `save-<horodatage>.png`) : plus d'emplacements, plus d'état Auto écrit en quittant | ✅ testé |
| Migration : au 1er lancement d'un jeu, l'ancien état le plus récent (0 à 4) devient `save.state` (renommé, date conservée) ; les autres anciens fichiers restent sur le disque | ✅ testé sur NSMB (état Auto de 22:10 repris) |
| Fenêtre **« Sauvegarde trouvée »** déplacée dans la scène de jeu : à chaque lancement d'un jeu qui a une sauvegarde (bibliothèque ou `-Rom`) → Charger la sauvegarde / Lancer sans charger, B = retour à la bibliothèque | ✅ testé (capture) |
| Menu pause : Reprendre / Sauvegarder / Charger / Volume / Quitter le jeu (Réinitialiser retiré) ; colonne « Sauvegarde » (miniature + date), « Charger » grisé s'il n'y en a pas | ✅ testé (captures) |
| Volume : barre de 10 segments en escalier + pourcentage, ←/→ par 10 %, A = couper / rétablir, clic sur un segment = ce niveau ; aides du bas adaptées à la ligne sélectionnée | ✅ testé (40 → 20 % → Muet → 40 %) |
| **Disposition DS partout** (jeu, bibliothèque, menus) : A = bouton de droite (EAST) = valider, B = bas (SOUTH) = retour, X = haut, Y = gauche (WEST) | ✅ codé ; **à tester à la manette** |
| Le temps de jeu ne compte qu'à partir du vrai démarrage (pas pendant la fenêtre de démarrage) | ✅ |

### v0.7 : menu pause simplifié

| Élément | État |
|---|---|
| Plus de fenêtre « Sauvegarde trouvée » : **la sauvegarde est toujours chargée** au lancement (après la 1re image) | ✅ testé |
| Menu pause : **Reprendre / Sauvegarder / Volume / Sauvegarder et quitter** (« Charger » retiré ; si la sauvegarde échoue, on ne quitte pas) | ✅ testé (captures) |
| Colonne de droite retirée : panneau plus étroit, **date et heure de la sauvegarde sous le titre du jeu** | ✅ testé |

### v0.8 : taille de la fenêtre et plein écran en jeu

| Élément | État |
|---|---|
| Correctif : la fenêtre dépassait de l'écran (la taille agrandie 2560×1369 était enregistrée comme taille normale, puis Windows ajoutait barre de titre et bords). On ne retient plus que la taille « normale », bornée à l'espace utilisable de l'écran | ✅ testé |
| Nouveau réglage `maximized` (vrai par défaut) : le launcher démarre **agrandi**, il occupe tout l'écran au-dessus de la barre des tâches | ✅ testé (capture) |
| **Les jeux passent en plein écran** (plein écran « bureau », sans changer la résolution) ; au retour à la bibliothèque, la fenêtre reprend son état d'avant (agrandie, normale, ou plein écran si F11) | ✅ testé : log `[fenêtre] plein écran : 2560 x 1440` puis `fenêtré : 2560 x 1369, agrandie` |
| F11 en jeu : temporaire (pas enregistré) ; F11 dans la bibliothèque : enregistré (`fullscreen`) | ✅ codé |
| **Stick gauche = croix** en jeu (`InputMapper::stick`) : direction appuyée au-delà de 50 % de la course, diagonales possibles | ✅ codé ; **à tester à la manette** |

### v0.9 : asservissement audio (phase 2)

| Élément | État |
|---|---|
| Plus de son jeté quand la file est pleine (cause de clics) : la vitesse de lecture est ajustée en continu (`SDL_SetAudioStreamFrequencyRatio`, ±0,5 % au plus, inaudible) pour garder ~60 ms de réserve | ✅ testé |
| Régulateur proportionnel + intégral sur une moyenne glissante de la file ; l'intégrale compense un écart durable (jeu un peu lent, horloge de la carte son) | ✅ testé |
| Amorçage : la carte son ne joue qu'une fois la réserve prête ; après un trou, on reconstitue la réserve (un seul court silence au lieu de clics) ; au-delà de 250 ms en file, on vide | ✅ codé |
| Statistiques toutes les 15 s dans la console : `[audio] réserve, vitesse, produit (Hz), trous, débordements` | ✅ |
| Mesures (NSMB, Debug) : 3 × 15 s avec une pause au milieu → **0 trou, 0 débordement**, réserve 55–64 ms, correction ≤ 0,22 %, production 32728 Hz = fréquence nominale | ✅ |

> **Avance rapide : abandonnée** (décision du 17/12/2026). Elle avait été codée puis retirée entièrement : ne pas la reproposer.

### v0.10 : affichage adapté à chaque écran (phase 1)

| Élément | État |
|---|---|
| L'image **remplit l'écran** quelle que soit sa résolution (plus le plus grand agrandissement qui tient, proportions conservées) au lieu d'un agrandissement entier : sur 1440p ×3,75 (960 × 1440) au lieu de ×3 (768 × 1152) ; sur 1080p ×2,81 (720 × 1080) au lieu de ×2 (512 × 768) | ✅ testé en 1440p (capture, log `[vidéo]`) |
| Pixels nets **sans irrégularités** : mode `SDL_SCALEMODE_PIXELART` (SDL 3.4) ; repli sur `NEAREST` si le moteur de rendu le refuse | ✅ |
| ~~Réglages `smoothVideo` / `integerScale`~~ : retirés en v0.11 (décision : toujours pixels nets et écran rempli) | — |
| Log de la taille d'affichage : `[vidéo] image 256 x 384 affichée en 960 x 1440 (×3.75) dans 2560 x 1440` | ✅ |

### v0.11 : écran Réglages (phase 7)

| Élément | État |
|---|---|
| `SettingsPanel` (`src/ui/SettingsPanel.*`, `assets/ui/settings.rml` + `.rcss`) : panneau par-dessus la bibliothèque, ouvert par **X** (manette), **Échap** (clavier) ou le bouton « Réglages » de l'en-tête | ✅ testé au clavier (captures) |
| Réglages : **Volume des jeux** (←→ par 10 %, A = muet), **Bibliothèque en plein écran**, **Dossier des ROMs** (A = choisir), **Actualiser la bibliothèque** (A = nouveau scan, affiche le nombre de jeux) | ✅ testé (captures) |
| Accueil simplifié : plus de boutons Dossier / Actualiser ni de raccourcis F2, F5, Y, Select ; tout passe par les Réglages (bouton de l'en-tête, X, Échap) | ✅ testé (capture) |
| Retirés à la demande : réglages Pixels et Taille de l'image (toujours nets, écran rempli), Sauvegarder en fermant la fenêtre (toujours non) | ✅ |
| Chaque changement est appliqué et enregistré tout de suite dans `settings.json` (log `[réglages] ...`) ; une explication du réglage sélectionné s'affiche sous la liste | ✅ |
| Navigation : haut/bas (en boucle), gauche/droite = valeur, A = valeur suivante / action, B / X / Start / Échap = fermer ; souris : survol, clic sur les flèches ‹ ›, clic sur le fond = fermer | ✅ |
| Correctif : la souris immobile volait la sélection (RmlUi envoie `Mouseover` quand le contenu change sous le curseur) → on écoute `Mousemove` (réglages et menu pause) | ✅ testé |

### v0.12 : curseur et tactile (phase 3)

| Élément | État |
|---|---|
| Le **curseur du cœur est désactivé** (`melonds_show_cursor = disabled`, il dessinait un petit carré dans l'image en plus du nôtre) ; `melonds_touch_mode = touch` (le stylet arrive toujours en pointeur) | ✅ vérifié dans les logs |
| Logs `[option]` : valeurs possibles de chaque option ; une valeur imposée par le launcher est vérifiée (si le cœur ne la connaît pas : log + valeur par défaut gardée) | ✅ |
| **Nouveau curseur** : anneau blanc bordé de sombre + point central (lisible sur tous les fonds), à la taille de l'écran ; **rouge avec disque plein pendant l'appui** ; disparaît 3 s après le dernier mouvement (reste visible pendant un appui) | ✅ testé (captures) |
| Stick droit **limité à l'écran tactile** (écran du bas en haut-bas, écran de droite en côte à côte), curseur placé au centre de l'écran du bas au démarrage | ✅ codé ; **à tester à la manette** |
| **Mode précision** : gâchette gauche (L2) maintenue → vitesse du stick divisée par 3 | ✅ codé ; **à tester à la manette** |
| Appui : clic gauche **ou** R2, quelle que soit la dernière source utilisée | ✅ |
| Souris : la flèche de Windows est cachée pendant le jeu (le curseur du stylet la remplace), réaffichée en pause et dans la bibliothèque | ✅ |
| Log de chaque appui souris : `[stylet] appui souris en 96, 269 (pixels DS ; fenêtre 1160, 1010)` | ✅ correspondance vérifiée |

### v0.13 : miniature de la sauvegarde dans la bibliothèque

| Élément | État |
|---|---|
| Colonne **« Sauvegarde »** à droite de la grille (`#preview` dans `library.rml`) : miniature des deux écrans en taille réelle (256 × 384, donc nette) et date « Le 18/12/2026 à 01:34 » | ✅ testé (capture Debug, NSMB) |
| Mise à jour à chaque changement de sélection (`LibraryScene::updatePreview`, appelée par `select`) ; `SaveManager` sert seulement à lire (pas d'accès disque en écriture) | ✅ |
| Jeu sans sauvegarde : emplacement vide « Pas encore de sauvegarde » + « Sauvegardez depuis le menu pause. » ; sauvegarde sans image : « Aperçu indisponible » | ✅ testé (capture Release) |
| Colonne cachée quand la bibliothèque est vide | ✅ codé |
| Correctif : dans RmlUi, un texte posé directement dans un conteneur `display: flex` ne s'affichait pas → emplacement vide en `display: block`, centré par la marge du haut | ✅ testé |

### v0.14 : disposition des écrans (phase 6)

| Élément | État |
|---|---|
| 4 dispositions proposées (`src/core/ScreenLayout.h`) : **Haut et bas** (256 × 384), **Côte à côte** (512 × 192), **Grand écran du haut** et **Grand écran tactile** (768 × 384 : un écran ×2 à gauche, l'autre en petit à droite) | ✅ testé (captures des 4) |
| Le launcher impose au cœur une seule disposition (`melonds_screen_layout1`, `melonds_number_of_screen_layouts = 1`, `melonds_hybrid_small_screen = one` : pas d'écran en double) | ✅ vérifié dans les logs |
| Menu pause : ligne **« Écrans »** (‹ › ou ←→, A = suivante) ; changement **immédiat** (le cœur relit ses options à l'image suivante), visible derrière le menu (2 images calculées sans entrée) ; **retenu pour ce jeu** (`screenLayout` dans `cache/library.json`) | ✅ testé (Grand écran tactile → Haut et bas en pause) |
| Réglages : **« Disposition des écrans »** = disposition des jeux qui n'en ont pas choisi une (`screenLayout` dans `settings.json`) | ✅ codé |
| Zone tactile du curseur au stick calculée selon la disposition (`touchAreaFor`) ; le curseur revient au centre de l'écran tactile quand elle change ; log `[écrans] ... écran tactile en x, y (l x h)` | ✅ zones vérifiées sur les captures ; stick **à tester à la manette** |
| Appui souris dans le grand écran tactile accepté par le cœur (clic sur « Options » de NSMB) | ✅ testé |
| `settings.json` écrit dans un fichier temporaire puis renommé | ✅ |

### v0.15 : favoris, tri et jaquettes (phase 5)

| Élément | État |
|---|---|
| **Favoris** : Y (manette, bouton de gauche), F (clavier) ou clic sur l'étoile de la carte ; étoile dorée sur la carte et ★ devant le titre ; les favoris sont **toujours en tête** (quel que soit le tri) ; `favorite` dans `cache/library.json`, conservé si la ROM est déplacée | ✅ testé au clavier (capture) |
| **Tri** : A–Z / Récents (dernière partie) / Plus joués (temps de jeu) ; Select (manette), T (clavier) ou bouton « Tri : ... » de l'en-tête ; enregistré (`librarySort` dans `settings.json`) | ✅ testé (capture) |
| Le tri ne modifie pas la bibliothèque : la scène garde l'ordre d'affichage (`order_`, positions → indices), tri « stable » (à égalité, ordre A–Z) | ✅ |
| **Jaquettes** : `covers/<code du jeu>.png` (à côté de l'exe) remplace l'icône si présent (hauteur 128, largeur selon l'image) ; Réglages → « Dossier des jaquettes » (A = ouvrir dans l'Explorateur, explication du nom à donner) | ✅ testé avec une image de test |
| Police de secours Segoe UI Symbol (`seguisym.ttf`) pour les symboles absents de Segoe UI (★) | ✅ |

### v0.16 : fondu au noir et sons d'interface (phase 6)

| Élément | État |
|---|---|
| **Fondu au noir** entre bibliothèque et jeu (`App`) : 0,2 s vers le noir, changement de scène pendant le noir (chargement du cœur, passage en plein écran), 0,2 s pour réapparaître ; entrées ignorées pendant le fondu sortant | ✅ testé (lancement → sauvegarder et quitter → retour) |
| **Sons d'interface** (`src/app/UiSounds.h`) : déplacement, valider, retour, changement de valeur ; fabriqués au démarrage (notes courtes, attaque et fin douces : pas de clic), sur un flux audio séparé du jeu | ✅ log `[sons] sons d'interface prêts` ; **à écouter** |
| Sons dans la bibliothèque (déplacement, jouer, favori, tri, réglages), les Réglages et le menu pause | ✅ codé |
| Réglages : **« Sons de l'interface »** Oui / Non (`uiSounds` dans `settings.json`) | ✅ codé |
| Sons remplaçables : `assets/sounds/move.wav`, `confirm.wav`, `back.wav`, `toggle.wav` (convertis automatiquement) | ✅ codé |

### v0.17 : messages d'erreur et pause automatique (phase 8)

| Élément | État |
|---|---|
| Lancement d'un jeu vérifié avant de charger le cœur, avec un message qui dit quoi faire : **ROM introuvable** (« actualise la bibliothèque »), **fichier qui n'est pas une ROM DS**, **émulateur absent**, émulateur qui ne se charge pas, ROM refusée par le cœur | ✅ testé (ROM absente, faux .nds) |
| Messages d'erreur en rouge, affichés 9 s dans la bibliothèque | ✅ testé (captures) |
| Au démarrage : avertissement si `melondsds_libretro.dll` est introuvable (« les jeux ne pourront pas démarrer ») | ✅ testé (log `[core] introuvable`) |
| **Manette débranchée en jeu → pause automatique** (seulement si c'était la manette active) + message « Manette débranchée : jeu en pause » (`Scene::onGamepadLost`) | ✅ codé ; **à tester à la manette** |

### v0.18 : logs dans un fichier, Release sans console, icône (phase 8)

| Élément | État |
|---|---|
| **Logs dans un fichier** (`src/app/FileLog.h`) : `logs/ds-launcher.log` à côté de l'exe, chaque ligne horodatée (`HH:MM:SS.mmm`), écrite tout de suite (rien de perdu en cas de plantage) ; rotation à chaque lancement (`.log` → `.1` → `.2`, 3 fichiers gardés) ; arrêt à 20 Mo ; la console Debug reçoit toujours les messages | ✅ testé |
| **Release sans console** (`WIN32_EXECUTABLE` en Release seulement) : le Debug garde sa console pour développer | ✅ vérifié (sous-système 2 = fenêtre) |
| **Icône** (`res/ds-launcher.ico`, `res/ds-launcher.rc`) : petite console sombre aux deux écrans, de 16 à 256 px, générée par `tools/make-icon.ps1` ; utilisée par l'exe (Explorateur) et la fenêtre (barre des tâches, `SDL_HINT_WINDOWS_INTRESOURCE_ICON`) | ✅ testé (icône extraite de l'exe) |
| Numéro de version unique (`src/app/Version.h`, `kAppVersion`) : log de démarrage, `SDL_SetAppMetadata`, Réglages, nom du paquet | ✅ |

### v0.19 : lancer avec Windows et dossier distribuable (phase 8)

| Élément | État |
|---|---|
| Réglages → **« Lancer avec Windows »** (`src/app/Autostart.*`) : valeur « DS Launcher » dans `HKCU\...\CurrentVersion\Run` (pas besoin d'être administrateur) ; l'état affiché est relu dans le registre (activé = la valeur pointe vers **cet** exe) | ✅ testé (valeur créée puis supprimée) |
| Version affichée en haut à droite des Réglages | ✅ testé (capture) |
| **`package.ps1`** : compile en Release puis prépare `dist\DS-Launcher-<version>\` (exe, DLL, `cores\`, `assets\`, dossiers `roms\` et `covers\` vides, `LISEZMOI.txt`) et son `.zip` ; `-NoBuild` pour réutiliser la compilation existante | ✅ testé (4,6 Mo) |
| `LISEZMOI.txt` (`res/`) : premier lancement, commandes manette et clavier, jaquettes, fichiers créés, licences | ✅ |
| Dossier du launcher déplacé : si le cœur enregistré dans `settings.json` n'existe plus, celui de `cores\` à côté de l'exe est utilisé (log `[config] cœur introuvable ...`) | ✅ testé (paquet copié puis déplacé) |

### v0.20 : statut Discord (Rich Presence)

| Élément | État |
|---|---|
| `src/app/DiscordPresence.*` : pendant une partie, Discord montre le **titre du jeu**, « Nintendo DS » et le temps écoulé ; statut retiré au retour à la bibliothèque ou à la fermeture | ✅ testé avec un faux serveur, puis accepté par le vrai Discord (log `[discord] statut affiché`) ; **rendu sur le profil à regarder** |
| Dialogue direct avec Discord par son tube nommé local (`\\.\pipe\discord-ipc-0` à `9`, JSON), sans bibliothèque ajoutée | ✅ |
| Fil séparé : Discord fermé (nouvel essai toutes les 15 s), figé ou arrêté en pleine partie ne gêne ni le jeu ni la fermeture | ✅ testé |
| Réglages → Système → **« Afficher le jeu sur Discord »** Oui / Non (`discordStatus` dans `settings.json`), lu au lancement de chaque jeu | ✅ testé (capture) |
| **Identifiant de l'application** : `kDiscordAppId` dans `src/app/DiscordPresence.h`, créé sur discord.com/developers/applications (pas un secret). Vide = rien n'est envoyé, et les Réglages le disent | ✅ renseigné |

### v0.21 : disposition « Paysage »

| Élément | État |
|---|---|
| 5e disposition **« Paysage »** (`rotate-left` chez melonDS DS) : les deux écrans tournés d'un quart de tour, l'écran du haut à gauche, l'écran tactile à droite (jeux tenus comme un livre) ; dans le menu pause et les Réglages | ✅ testé (captures NSMB et Brain Training : texte du mode livre à l'endroit) |
| Correctif : melonDS DS ne tourne pas l'image lui-même, il le **demande au launcher** (`RETRO_ENVIRONMENT_SET_ROTATION`, ignorée jusqu'ici : l'image restait droite). `LibretroCore::rotation()` la retient, `VideoOutput` dessine la texture tournée (`SDL_RenderTextureRotated`) | ✅ testé (log `[vidéo] rotation demandée par le cœur : 1 × 90°`) |
| `VideoOutput` décrit l'image **telle qu'affichée** (taille 384 × 256, rectangle) : souris, curseur du stylet et zone tactile (192, 0, 192 × 256) n'ont rien à savoir de la rotation ; le cœur attend le pointeur dans ces mêmes coordonnées | ✅ testé (clic sur une langue de Brain Training) ; stick **à tester à la manette** |
| Miniature de la sauvegarde tournée comme à l'écran ; dans la bibliothèque, hauteur automatique (proportions gardées) | ✅ testé (capture) |

### v0.22 : parties à deux (étape 1 : le moteur)

Principe : melonDS DS émule la puce sans-fil de la DS et confie ses paquets au launcher (interface libretro **netpacket**, `RETRO_ENVIRONMENT_SET_NETPACKET_INTERFACE` = commande 78, ignorée jusqu'ici). Le launcher les transporte en **UDP** jusqu'à l'autre launcher. Le cœur n'envoie que des paquets « non fiables » et n'attend une réponse que 25 ms : d'où UDP plutôt que TCP.

| Élément | État |
|---|---|
| `src/net/NetSession.*` : hôte (identifiant 0, écoute sur le port **55440**) et invité (identifiant 1, « Bonjour » chaque seconde jusqu'à la réponse) ; deux joueurs au plus ; présence (« ping » chaque seconde, joueur perdu après 6 s sans nouvelles) ; départ annoncé (« au revoir ») ; l'invité se reconnecte tout seul | ✅ testé |
| Vérifications à la connexion : **même jeu** (code du jeu) et **pseudos différents**, sinon refus expliqué | ✅ (même jeu testé ; refus non testés) |
| `LibretroCore` : commande 78 (garde les fonctions du cœur, `netStart/netReceive/netStop...`), `GET_USERNAME` (pseudo) ; la session est fermée avant le déchargement du jeu | ✅ |
| Adresse MAC : sans firmware, melonDS DS donne la même à toutes les consoles (elles ne se voient pas). En partie à deux, le launcher impose `melonds_mac_address_mode = from-username` : MAC calculée à partir du pseudo (`playerName` dans `settings.json`, sinon « Joueur 1 » / « Joueur 2 ») | ✅ testé (deux MAC différentes, pseudos affichés dans le jeu) |
| Ligne de commande : `ds-launcher.exe jeu.nds --heberger[=adresse][:port]`, `--rejoindre=adresse[:port]`, `--nom=Pseudo`, `--fenetre` (jeu en fenêtre, pour deux launchers sur un PC) | ✅ |
| F4 (recharger la sauvegarde) refusé quand l'autre joueur est là ; le réseau continue pendant la pause | ✅ |
| Journal : bavardage Wi-Fi du cœur (~1000 lignes/min) filtré, messages identiques consécutifs comptés au lieu d'être répétés | ✅ testé |
| **Test sur un PC** (deux copies de la Release, 127.0.0.1) : New Super Mario Bros., Mario contre Luigi : chaque console trouve l'autre, menus synchronisés, course lancée, Luigi bouge chez l'hôte quand l'invité le dirige | ✅ testé (captures) |

### v0.23 : parties à deux (étape 2 : le menu)

| Élément | État |
|---|---|
| Panneau **« Jouer à deux »** (`src/ui/NetplayPanel.*`, `assets/ui/netplay.rml` + `netplay.rcss`, style des Réglages réutilisé) pour le jeu sélectionné : Pseudo, Créer la partie, Adresse de l'hôte, Rejoindre la partie. Ouvert par **R** (manette), **D** (clavier) ou le bouton « Jouer à deux » de l'en-tête ; aide « R À deux » en bas | ✅ testé (captures) |
| Saisie au clavier du pseudo (10 caractères au plus, UTF-8) et de l'adresse (lettres, chiffres, `.` `:` `-`), **Ctrl+V** pour coller, Entrée valide, Échap annule ; Ctrl seul ne tape rien (AltGr si) ; après l'adresse, la sélection passe sur « Rejoindre » | ✅ testé (pseudo tapé, adresse collée) |
| Pseudo et dernière adresse enregistrés (`playerName`, `netplayAddress` dans `settings.json`) ; « Rejoindre » sans adresse ouvre la saisie ; adresse mal écrite : message sous la ligne ; adresse introuvable : message rouge dans la bibliothèque | ✅ testé (« 127.0.0.1v » refusée proprement) |
| Adresses de ce PC (`localAddresses()`, `GetAdaptersAddresses`) : cartes actives avec passerelle ; affichées dans le panneau (« réseau local » ; depuis le 23/12/2026 : adresses privées seulement, plus de Tailscale) et dans le message de l'hôte en jeu | ✅ testé (192.168.1.107 trouvée) |
| `parseNetplayAddress` (adresse et « :port ») partagé par la ligne de commande et le panneau | ✅ |
| LISEZMOI : section « Jouer à deux » (étapes, pare-feu, Tailscale ou port UDP 55440 ; partie Internet retirée le 23/12/2026) | ✅ |
| Test : invité lancé par le panneau (pseudo « Luigi ») → l'hôte affiche « Luigi a rejoint la partie » | ✅ testé |
| « Créer la partie » depuis le panneau (écoute sur toutes les adresses → question du pare-feu de Windows) | ✅ testé par toi sur deux PC du même réseau (« marche niquel ») |

### v0.24 : parties à deux (étape 3 : retours du premier essai) et licence

| Élément | État |
|---|---|
| **Licence** : texte complet de la GPL-3 (`res/licences/GPL-3.0.txt`) et notice du cœur (`res/licences/melonDS-DS.txt`), copiés dans le paquet (`licences\`) par `package.ps1` ; `README.md` pour le dépôt GitHub | ✅ |
| **Menu sans pause** en partie à deux : Échap ouvre le menu (titre « Menu » au lieu de « Pause », message « le jeu continue pendant le menu »), le cœur continue de tourner (`GameScene::update`), le son aussi ; les touches du joueur sont ignorées tant que le menu est ouvert | ✅ testé (le titre de NSMB s'anime derrière le menu, pas de « Timeout » dans le journal) |
| **Jeux compatibles** : `assets/multiplayer.json` (code du jeu sur 3 lettres → mode, testé ou non), lu par `src/library/MultiplayerGames.h`. Bouton « Jouer à deux » et aide « R À deux » cachés pour les autres jeux ; mode affiché dans la fiche (« À deux : … (non testé) ») et dans le panneau. Seul NSMB (A2D) est testé ; 16 autres jeux listés comme « non testé » | ✅ testé (bouton présent pour Animal Crossing, absent pour Les Ch'tis) |
| **Jeux compatibles en dur** : le fichier `assets/multiplayer.json` est remplacé par la table `kMultiplayerGames` dans `src/library/MultiplayerGames.h`, qui ne contient que les jeux essayés : NSMB (A2D) seul. Plus de mention « (non testé) » | ✅ compilé |
| **CI GitHub Actions** (`.github/workflows/release.yml`) : à chaque push sur `main` (sauf fichiers `.md`) ou à la main (« Run workflow »), compile sur `windows-latest` (vcpkg cloné, dépendances en cache), télécharge le cœur melonDS DS **v1.4.0 officiel** (empreinte SHA-256 vérifiée), lance `package.ps1` et publie la release `v<version>` avec `DS-Launcher-<version>.zip`. Même version déjà publiée : remplacée par le nouveau commit | ✅ étapes testées sur un clone propre (paquet OK en 157 s ; cœur GitHub testé à deux sur un PC) ; à vérifier au premier push |
| **Adresse Internet** dans « Créer la partie » : demandée à `api.ipify.org` (HTTPS, WinHTTP) sur un fil détaché à chaque ouverture du panneau (`src/net/PublicAddress.*`) ; ligne « recherche » en attendant, « introuvable » si pas d'accès ; ajoutée sous les adresses locales (« Internet »), copiable ; la sélection est gardée quand la liste se refait | **retiré** le 23/12/2026 (jeu par Internet abandonné ; `PublicAddress.*` et WinHTTP supprimés) |
| **Plantage à la fermeture** (version Debug surtout, 7 fichiers `CrashDumps` lus avec dbghelp) : `LibraryScene` ne retirait pas ses écouteurs RmlUi ; `Close()` détruit le document plus tard et RmlUi appelait alors `OnDetach` sur la scène déjà détruite (`EventDispatcher::DetachAllEvents`, pendant `Rml::Shutdown`). Écouteurs retirés dans le destructeur | ✅ testé (bibliothèque → jeu → retour → fermeture : « fin (code 0) », plus de fichier de plantage) |
| **Délai affiché en jeu** : Ping chaque seconde avec l'heure d'envoi (µs), réponse Pong immédiate ; réception sur un **fil séparé** (`NetSession::receiveLoop`, `select` + file `inbox_` vidée par `receiveAll`), sinon le délai était faussé d'une image (~16 ms). Minimum des 5 dernières mesures. Indicateur `#net-delay` en haut à droite (vert ≤ 12 ms, orange ≤ 20 ms, rouge au-delà, `delayQuality`) et message au premier délai fiable (« Délai avec Luigi : 8 ms : parfait… ») | ✅ testé (délai simulé 0 / 12 / 30 ms par envoi → mesuré 0 / 24 / 61 ms ; partie Mario contre Luigi à pleine vitesse) |
| **Délai simulé pour les tests** : variable d'environnement `DSL_LATENCE_MS` (chaque envoi retardé de N ms, `NetSession::flushDelayed`) ; `run.ps1 -Latency N` dans le scratchpad. Mesures avec NSMB (Mario contre Luigi, après « Faire une partie ? Oui ») : aller-retour 10 ms → 100 % de la vitesse ; 24 ms → 62 % ; 60 ms → 6 % (hôte) | ✅ mesuré |
| **Panneau refait** (`netplay.rml/.rcss`, `NetplayPanel`) : pseudo dans un vrai champ (fond sombre, bord, texte d'exemple grisé, bord rouge en saisie, curseur clignotant) ; deux cartes côte à côte : « Créer la partie » (adresses du PC, A ou clic = **copier l'adresse** dans le presse-papiers, mot sur Tailscale) et « Rejoindre un ami » (champ d'adresse, bouton « Rejoindre », erreur dessous) ; navigation en 2D (haut/bas dans une carte, gauche/droite change de carte, au-dessus = pseudo) ; aides du bas selon l'élément | ✅ testé (captures : panneau, saisie de l'adresse, passage sur « Rejoindre ») |

**Commandes**
- Bibliothèque : croix ou stick gauche (avec répétition), A (droite) / Start / Entrée = jouer, Y (gauche) / F = favori, Select / T = changer le tri, R / D = jouer à deux, X (haut) / Échap = réglages (dossier des ROMs, jaquettes et actualisation s'y trouvent).
- Réglages : haut/bas = choisir, gauche/droite = changer, A = valider, B / X / Échap = fermer.
- En jeu : disposition DS, croix ou stick gauche pour se déplacer. **Stylet** : souris (clic gauche = appui) ou stick droit + R2, L2 maintenu = mode précision. **Menu pause** : Échap, Select + Start ou bouton Guide. F2 = sauvegarder, F4 = recharger la sauvegarde.
- Menu pause : haut/bas = choisir, A = valider, B / Start / Échap = reprendre ; sur la ligne Volume : gauche/droite = régler, A = couper / rétablir ; sur la ligne Écrans : gauche/droite (ou A) = disposition suivante, retenue pour ce jeu.
- Branchement à chaud. Toutes les manettes sont ouvertes : la dernière dont on touche un bouton ou un stick devient active (log `[manette] manette active : ...`).

**Problèmes connus / limites**
- Fermer la fenêtre (croix) ne sauvegarde pas la partie (décision du 18/12/2026) : seuls « Sauvegarder » et « Sauvegarder et quitter » le font (les sauvegardes internes du jeu, elles, sont toujours écrites par le cœur).
- Un jeu dont la sauvegarde date d'avant la v0.6 (anciens `0.state` à `4.state`, pas encore migrés) affiche « Pas encore de sauvegarde » tant qu'il n'a pas été lancé une fois (c'est le lancement qui fait la migration).
- RmlUi : éviter le texte directement dans un conteneur `display: flex` (il ne s'affiche pas) ; l'entourer d'un élément ou utiliser `display: block`.
- Tests automatiques : une capture d'écran GDI (`CopyFromScreen`) d'un jeu en plein écran est noire ; utiliser `PrintWindow` avec `PW_RENDERFULLCONTENT` (2). Pour que les touches simulées arrivent, la fenêtre doit être au premier plan : Windows refuse `SetForegroundWindow` si un autre programme est actif, sauf juste après un appui simulé sur Alt.
- Les stats `[audio]` d'une période avec une pause affichent une production inférieure à 32728 Hz : normal, le jeu est arrêté pendant ce temps.
- Un état melonDS pèse ~18 Mo par jeu. Compression possible plus tard.
- Sauvegardes en jeu : gérées par le cœur lui-même (`saves/melonDS DS/`, log `Installed 8192-byte SRAM`). À confirmer en sauvegardant dans un jeu puis en relançant.
- Ne jamais appeler `Rml::ReleaseTextures()` : les images libérées ne sont pas rechargées (carrés blancs). Pour changer une image, changer son nom de fichier.
- Chemins des images RmlUi : uniquement `[A-Za-z0-9_-]` (espaces, parenthèses, virgules ou accents empêchent le chargement).
- La boîte « Choisir un dossier » est celle de Windows : elle ne se pilote pas à la manette (souris/clavier).
- Les aides affichent les lettres DS (A = bouton de droite...) : sur une manette Xbox, le A de l'aide est le bouton marqué B. C'est voulu (disposition DS).
- Si une ROM est supprimée définitivement, ses statistiques restent dans l'historique du cache (sans gêne).
- Jaquettes : PNG uniquement (SDL3_image est compilé avec le seul format PNG). Remplacer une jaquette déjà affichée demande de relancer le launcher (cache d'images de RmlUi) ; en ajouter une nouvelle : « Actualiser » suffit.
- La version Release n'a pas de console : ses messages sont dans `build\Release\logs\ds-launcher.log` (les tests automatiques lisent ce fichier).
- Si le dossier des ROMs est déplacé, il faut le choisir à nouveau dans les Réglages (seul le cœur a une solution de repli).
- Pas d'installeur : le paquet est un dossier à dézipper (Inno Setup possible plus tard).
- « Lancer avec Windows » pointe vers l'exe qui l'a activé : après avoir déplacé le dossier, le réglage apparaît « Non » et il faut le réactiver.
- Parties à deux : la saisie du pseudo et de l'adresse se fait au clavier (pas de clavier virtuel à la manette). Seules les adresses privées du réseau local sont affichées (10.x, 172.16-31.x, 192.168.x) ; rien n'empêche techniquement de taper une autre adresse, mais le jeu par Internet n'est plus documenté ni proposé. Au premier lancement en hôte sur toutes les adresses, Windows demande l'autorisation du pare-feu.
- **Parties à deux : limite du sans-fil DS (raison de l'abandon du jeu par Internet).** Une fois la partie lancée, chaque image attend la réponse de l'autre console (le cœur patiente jusqu'à 25 ms). Au-delà d'environ 10 à 15 ms d'aller-retour, le jeu ralentit (24 ms : 62 % ; 60 ms : 6 %, ressenti « super long »). Rien à corriger côté launcher. Sur le même réseau, préférer l'Ethernet au Wi-Fi.
- Parties à deux : le menu ne met plus le jeu en pause (sinon l'autre console attend des réponses et se fige) ; contrepartie : pendant le menu, le jeu continue et son personnage reste immobile. « Sauvegarder » dans ce menu enregistre l'état du moment, mais recharger un état en partie à deux n'a pas de sens (F4 refusé).
- Parties à deux : seul New Super Mario Bros. a le bouton (table `kMultiplayerGames`). Un jeu n'est ajouté qu'après un essai réussi ; ceux qui demandent la Nintendo WFC ne marcheront pas (pas gérée).
- Le cœur du dépôt local (`cores/`, venu de RetroArch, 5,3 Mo) n'est pas le même fichier que celui de la CI (release GitHub v1.4.0, 9,7 Mo) : même version, tous deux testés à deux. Pour une partie à deux, le plus sûr est que les deux joueurs prennent le zip de la release.
- Avertissement C4244 dans `third_party/rmlui_backends/RmlUi_Renderer_SDL.cpp` (ligne 72) visible seulement sur une compilation complète : code copié de RmlUi, laissé tel quel.
- Tests automatiques : « Copier l'adresse » écrit dans le vrai presse-papiers de Windows ; ne pas l'activer dans un test (ou sauvegarder et remettre le presse-papiers).
- Les tests automatiques à deux ont été interrompus une fois par la mise en veille de la manette Xbox (pause automatique des deux launchers) : normal.

**Prochaines étapes**
0. **Parties à deux** (même réseau seulement) : essayer d'autres jeux (pistes : Mario Kart DS, Animal Crossing, Pokémon, Mario Party DS) et ajouter ceux qui marchent à `kMultiplayerGames` (`src/library/MultiplayerGames.h`). Plantage de l'hôte vu lors de l'essai par Internet : cause non confirmée (un plantage à la fermeture a été corrigé) ; s'il revient, récupérer `logs\ds-launcher.log` et `%LOCALAPPDATA%\CrashDumps`.
0. Regarder le rendu du statut Discord sur le profil et dans la liste des membres.
1. Tester à la manette : écran Réglages (X), curseur au stick droit (dans chaque disposition), R2, mode précision L2, pause automatique en débranchant la manette.
2. Écouter les sons d'interface et les ajuster (ou les remplacer par des `.wav` dans `assets/sounds/`).
3. Plus tard : refonte visuelle (couleurs), puis v2 : mapping configurable, puis v3 : jeux 3DS (voir « v3 » à la fin de la partie 4).
4. **Avertissement SmartScreen** (« Windows a protégé votre ordinateur ») au premier lancement d'un exe téléchargé, non signé :
   - tout de suite : expliquer dans le LISEZMOI et le texte des releases « clic droit sur le zip → Propriétés → Débloquer » avant d'extraire (ou « Informations complémentaires → Exécuter quand même », une seule fois par fichier) ;
   - durable : faire signer l'exe par la CI. Piste retenue : **SignPath Foundation** (gratuit pour les projets libres ; il faut d'abord un fichier `LICENSE` pour le code du launcher à la racine du dépôt, puis postuler ; signataire affiché « SignPath Foundation »). Écartés pour l'instant : Microsoft Artifact Signing (réservé aux particuliers des États-Unis et du Canada), certificat acheté (200 à 400 €/an). Même signé, la réputation SmartScreen se construit avec les téléchargements.

---

## 1. Choix techniques

| Besoin | Choix | Rôle |
|---|---|---|
| Langage | **C++20** | Le langage natif de libretro, sans couche intermédiaire |
| Build | **CMake + vcpkg** (mode manifeste) | Dépendances téléchargées et compilées automatiquement |
| Fenêtre, rendu, audio, manettes | **SDL3** | Un seul socle pour tout le bas niveau |
| Émulation | **melonDS DS** (`melondsds_libretro.dll`) | Cœur libretro chargé dynamiquement |
| API d'émulation | **libretro** (`libretro.h`) | Contrat entre ton launcher et le cœur |
| Interface du launcher | **RmlUi** (HTML/CSS pour jeux) | Bibliothèque, menus, menu pause, thèmes |
| Écrans de debug / réglages avancés | **Dear ImGui** | Options du cœur, logs, outils internes |
| Config / cache | **nlohmann-json** | `settings.json`, `bindings.json`, `library.json` |

**Principe** : une seule fenêtre SDL et une machine à scènes (`Bibliothèque → Jeu → Pause → Jeu → Bibliothèque`). Lancer un jeu = charger le cœur et changer de scène, pas ouvrir un autre programme.

**Écran tactile sur PC** : le launcher gère lui-même un « stylet virtuel » :
- **souris** : clic gauche = stylet ;
- **manette** : le stick droit déplace un curseur, et R2 = appuyer avec le stylet.

Le launcher transmet la position au cœur via `RETRO_DEVICE_POINTER`. Le cœur ne sait pas d'où vient l'entrée.

---

## 2. Installation de l'environnement (phase 0, ½ journée)

1. **Visual Studio 2022 ou plus récent** (Community suffit), avec la charge de travail *« Développement Desktop en C++ »* (elle inclut CMake).
2. **vcpkg** :
   ```powershell
   git clone https://github.com/microsoft/vcpkg C:\dev\vcpkg
   C:\dev\vcpkg\bootstrap-vcpkg.bat
   setx VCPKG_ROOT C:\dev\vcpkg
   ```
   (Rouvre ton terminal ou Visual Studio après le `setx`.)
3. **Le cœur** : installe RetroArch, télécharge le cœur *melonDS DS* via son téléchargeur de cœurs, puis copie `melondsds_libretro.dll` (dossier `cores/` de RetroArch) dans `ds-launcher/cores/`. RetroArch ne sert qu'à ça.
4. **`libretro.h`** : déjà inclus dans le squelette (`third_party/libretro/`). C'est ta documentation de référence, très commentée.
5. **Compiler** :
   ```powershell
   cd ds-launcher
   cmake --preset default        # 1re fois : vcpkg compile SDL3 etc. (plusieurs minutes)
   cmake --build --preset debug
   .\build\Debug\ds-launcher.exe "D:\Jeux\DS\MonJeu.nds"
   ```
   Ou dans Visual Studio : *Fichier → Ouvrir → Dossier* sur `ds-launcher/` (les presets sont détectés automatiquement).

**Validation** : la fenêtre s'ouvre, les logs affichent le nom et la version du cœur, puis le jeu démarre.

---

## 3. Structure du projet (cible)

```
ds-launcher/
├── CMakeLists.txt
├── CMakePresets.json
├── vcpkg.json
├── cores/                      # melondsds_libretro.dll (copiée à la compilation)
├── third_party/
│   ├── libretro/libretro.h
│   └── rmlui_backends/         # backends SDL de RmlUi (phase 6)
├── assets/
│   ├── ui/                     # *.rml (HTML) et *.rcss (CSS) de l'interface
│   ├── fonts/
│   └── sounds/
└── src/
    ├── main.cpp                # init SDL, boucle principale, scènes
    ├── app/
    │   ├── App.h/.cpp          # possède fenêtre, renderer, scènes, config
    │   ├── Scene.h             # interface : handleEvent / update / render
    │   └── Config.h/.cpp       # lecture/écriture JSON
    ├── core/
    │   ├── LibretroCore.h/.cpp # ✅ fourni : DLL, callbacks, environment, options
    │   ├── VideoOutput.h/.cpp  # texture, mise à l'échelle, letterbox
    │   ├── AudioOutput.h/.cpp  # flux audio SDL3 + asservissement
    │   ├── InputMapper.h/.cpp  # manette/clavier/souris -> joypad + pointeur
    │   └── SaveManager.h/.cpp  # SRAM, save states, miniatures
    ├── library/
    │   ├── NdsRom.h/.cpp       # lecture en-tête + banner (titre FR, icône)
    │   └── Library.h/.cpp      # scan du dossier, cache, temps de jeu
    └── ui/
        ├── LibraryScene.cpp    # grille de jeux (RmlUi)
        ├── GameScene.cpp       # jeu + curseur stylet
        ├── PauseScene.cpp      # overlay pause (RmlUi)
        ├── SettingsScene.cpp   # réglages + config manette
        └── DebugOverlay.cpp    # ImGui : options du cœur, fps, logs
```

> Le **squelette fourni** contient `main.cpp` et `core/LibretroCore.*`. Il fait déjà tourner un jeu avec image, son, manette et stylet, en version minimale. Les phases suivantes consistent surtout à **découper `main.cpp`** dans les classes ci-dessus, puis à les enrichir.

---

## 4. Phases de développement

Chaque phase se termine par un **critère de validation**. Commit Git à chaque validation.

---

### Phase 1 : cœur libretro et vidéo (2 à 3 jours) · *squelette fourni*

Ce qui est déjà en place dans `LibretroCore` :
- [x] Chargement de la DLL (`SDL_LoadObject` / `SDL_LoadFunction`) et vérification de `retro_api_version`.
- [x] Ordre d'initialisation correct : `retro_set_environment` → autres `set_*` → `retro_init`.
- [x] `retro_load_game`, avec lecture du fichier en mémoire si `need_fullpath == false`.
- [x] Callbacks statiques redirigés vers l'instance (libretro n'a pas de pointeur « user data »).
- [x] `environment` : format de pixels, dossiers system/save, interface de log, langue FR, refus du rendu matériel, géométrie, options du cœur (v0/v1/v2 + INTL), messages.
- [x] Log **une seule fois** de chaque commande non gérée.

À faire :
- [x] Lancer avec un vrai jeu et **lire les logs** : liste des options exposées (`[option] ...`) et commandes `[env]` non gérées.
- [x] Vérifier que le cœur accepte bien le **rendu logiciel** après le refus de `SET_HW_RENDER`.
- [x] Extraire la partie vidéo de `main.cpp` dans `VideoOutput` : texture recréée quand la taille change, `pitch` respecté, échelle entière avec letterbox, rectangle de destination exposé.
- [x] Affichage : toujours pixels nets (mode pixel art) et écran rempli, adapté à chaque résolution (v0.10 ; options retirées à la demande).

**Validation** : 3 jeux différents démarrent et s'affichent correctement, aux tailles de fenêtre normale et plein écran (F11).

---

### Phase 2 : audio et cadence (1 à 2 jours)

Déjà en place : un flux `SDL_AudioStream` à la fréquence du cœur (SDL3 rééchantillonne automatiquement), asservi sur une réserve de 60 ms (v0.9), et une boucle cadencée à `av_info.timing.fps` grâce à `SDL_DelayPrecise`.

À faire (`AudioOutput`) :
- [x] **Asservissement dynamique** (v0.9) : `SDL_GetAudioStreamQueued` mesuré à chaque paquet, cible 60 ms, vitesse de lecture ajustée de ±0,5 % au plus (`SDL_SetAudioStreamFrequencyRatio`), régulateur proportionnel + intégral, amorçage de la réserve.
- [ ] Option **VSync** (`SDL_SetRenderVSync`) : comparer la fluidité entre « cadence par l'audio » et « cadence par l'écran ».
- [x] Volume, mute, et coupure du son en pause (v0.5).
- ~~Avance rapide~~ : abandonnée (décision du 17/12/2026).

**Validation** : 15 minutes de jeu sans craquement, sans dérive ni saccade visible.

---

### Phase 3 : entrées et stylet (2 à 3 jours)

Déjà en place : mapping positionnel façon Nintendo (A = bouton droit, B = bas, X = haut, Y = gauche), clavier de secours, branchement à chaud, et stylet souris + stick droit + R2 avec curseur affiché.

À faire (`InputMapper`) :
- [ ] Mapping **configurable** chargé depuis `bindings.json` (bouton SDL ou touche → ID libretro), avec un profil par manette (clé = GUID SDL).
- [x] Courbe du stick : zone morte + courbe quadratique ; bouton **précision** (L2 maintenu) qui divise la vitesse par 3 (v0.12). Pas de réglage dans l'interface (choix du 18/12/2026 : écran Réglages simple).
- [~] **Raccourcis** : menu pause (Select + Start ou bouton Guide) fait ; inverser les écrans / changer de disposition : avec la phase 6.
- [x] Curseur du cœur désactivé (`melonds_show_cursor = disabled`, `melonds_touch_mode = touch`) : un seul curseur (v0.12).
- [x] Curseur lisible : anneau blanc bordé de sombre + point central, rouge avec disque plein pendant l'appui (v0.12).
- [x] Curseur au stick limité à **l'écran tactile** (dispositions haut-bas et côte à côte) (v0.12).

**Validation** : finir un passage d'un jeu très tactile **uniquement à la manette**, de façon confortable.

---

### Phase 4 : sauvegardes et états (1 à 2 jours) · *jalon MVP*

- [~] **Sauvegardes in-game** : melonDS DS écrit lui-même ses sauvegardes dans `saves/melonDS DS/` (vu dans les logs). Reste à confirmer avec une vraie sauvegarde en jeu.
- [x] **Save state** (un seul par jeu depuis la v0.6) : `retro_serialize_size` → `retro_serialize` → `saves/states/<code>_<nom ROM>/save.state`, et `retro_unserialize` pour recharger. Fichier temporaire puis renommage.
- [x] **Miniature** à chaque sauvegarde : copie de la dernière image dans `VideoOutput`, PNG `save-<horodatage>.png` (nom unique à cause du cache d'images de RmlUi).
- [x] La sauvegarde est chargée automatiquement au lancement, « Sauvegarder et quitter » dans le menu pause (v0.7 ; remplace l'état Auto, les emplacements et la fenêtre de choix des v0.4–0.6).
- [x] Garantir que `retro_unload_game()` est **toujours** appelé (destructeur RAII), y compris quand on revient à la bibliothèque.

**Validation (MVP)** : sauvegarder dans le jeu, fermer, relancer : la progression est là. Les états se chargent sans crash.

---

### Phase 5 : bibliothèque de jeux (1 à 2 jours)

**`NdsRom` : lecture de la ROM** (tout en little-endian) :

| Offset | Taille | Contenu |
|---|---|---|
| `0x000` | 12 | Titre interne (ASCII) |
| `0x00C` | 4 | **Code du jeu** (ex. `ADME`), qui sert d'identifiant unique |
| `0x068` | 4 | Offset du **banner** |

**Banner** (à partir de son offset) :

| Offset | Taille | Contenu |
|---|---|---|
| `+0x020` | 512 | Icône 32×32, 4 bits par pixel, en **tuiles 8×8** (grille de 4×4 tuiles) |
| `+0x220` | 32 | Palette de 16 couleurs **BGR555** (couleur 0 = transparente) |
| `+0x240 + langue × 0x100` | 256 | Titre UTF-16LE (0 JP, 1 EN, **2 FR**, 3 DE, 4 IT, 5 ES), souvent sur 2 ou 3 lignes |

- [x] Décoder l'icône en RGBA. Pour chaque tuile `(tx, ty)` et pixel `(x, y)` : octet = `(ty*4+tx)*32 + y*4 + x/2`, puis quartet bas pour `x` pair, haut pour `x` impair.
- [x] Convertir BGR555 → RGB888 : `r = (c & 31) << 3`, `g = ((c >> 5) & 31) << 3`, `b = ((c >> 10) & 31) << 3`.
- [x] `Library` : scan récursif du dossier (`std::filesystem`), cache dans `library.json` (clé = chemin + taille + date), icônes en cache PNG ou directement en textures.
- [x] Métadonnées : temps de jeu, dernière partie, favori (v0.15), disposition des écrans par jeu (v0.14).
- [x] Jaquettes optionnelles : `covers/<code_jeu>.png`, utilisées si présentes (v0.15).
- [x] Rescan au démarrage + action « Actualiser ».

**Validation** : poser une nouvelle ROM dans le dossier → elle apparaît avec son titre français et son icône.

---

### Phase 6 : interface du launcher avec RmlUi (4 à 6 jours)

**Intégration :**
- [x] Activer `RmlUi` dans `CMakeLists.txt`.
- [x] Copier depuis le dépôt RmlUi (dossier `Backends/`) le **backend plateforme SDL** et le **renderer SDL** dans `third_party/rmlui_backends/`, compilés pour **SDL3**.
- [x] Une seule `Rml::Context` partagée, avec les documents `.rml`/`.rcss` dans `assets/ui/`.
- [x] Charger une police (`Rml::LoadFontFace`) qui contient les accents (Segoe UI).

**Scènes :**
- [x] **Bibliothèque** : grille d'icônes, titre et temps de jeu du jeu sélectionné, miniature et date de la sauvegarde (v0.13), tri A–Z / récents / plus joués avec les favoris en tête (v0.15).
- [x] **Navigation 100 % manette** : flèches, validation, retour, avec répétition quand on maintient une direction et un focus bien visible.
- [x] **Transition vers le jeu** : fondu au noir → `loadCore` + `loadGame` → fondu d'entrée. Retour : `unloadGame` → fondu → bibliothèque (v0.16).
- [x] **Menu pause en overlay** : dernière image du jeu assombrie en fond, avec Reprendre / Sauvegarder / Volume / Sauvegarder et quitter (date de la sauvegarde sous le titre) et Écrans (disposition, v0.14).
- [x] Sons d'interface, joués via un second flux SDL : fabriqués au démarrage, remplaçables par des WAV (v0.16).

**Validation** : du lancement de l'application jusqu'au retour à la bibliothèque, tout se fait sans clavier ni souris.

---

### Phase 7 : réglages et configuration manette (2 jours)

- ~~Assignation des touches guidée~~ : abandonnée (le mapping configurable est reporté en v2).
- [~] Réglages du stylet : valeurs fixées dans le code (zone morte 15 %, 260 px DS/s, précision ÷3) ; pas d'écran de réglage prévu.
- [x] **Écran Réglages** (v0.11) : volume, plein écran de la bibliothèque, dossier des ROMs, actualiser la bibliothèque. (Disposition des écrans : avec la phase 6 ; réglages du stylet : avec la phase 3.)
- [x] Dossier de ROMs (boîte de dialogue système, v0.3).
- ~~Overlay ImGui~~ (abandonné le 18/12/2026) (touche F1, en debug) : toutes les options du cœur sous forme de listes déroulantes, générées depuis `core.options()`, plus fps, niveau du tampon audio et logs. Appliquer une option = `setOption` → le cœur la relit via `GET_VARIABLE_UPDATE`.

> Pour afficher toutes les valeurs possibles d'une option (et pas seulement la valeur par défaut), étendre `registerDefault` pour stocker aussi la liste `values[]` de chaque définition.

**Validation** : brancher une autre manette, la configurer entièrement depuis l'interface, puis jouer.

---

### Phase 8 : finitions et distribution (1 à 2 jours)

- [x] Gestion des erreurs avec messages clairs : DLL absente, ROM illisible, cœur qui refuse le jeu (v0.17).
- [x] Manette débranchée en jeu → pause automatique (v0.17).
- [x] Logs dans un fichier (`SDL_SetLogOutputFunction`) avec rotation (v0.18).
- [x] Build **Release**, et en option sous-système Windows (pas de console) pour la version finale (v0.18).
- [x] Icône d'application (fichier `.rc`) (v0.18).
- [x] Dossier distribuable : `ds-launcher.exe` + DLL SDL3 (copiées automatiquement par vcpkg) + `cores/` + `assets/` (`package.ps1`, v0.19). Installeur optionnel (Inno Setup) : pas fait.
- [x] Option « lancer au démarrage de Windows » et plein écran par défaut, pour un effet console (v0.19).

### v3 (plus tard) : jeux 3DS

Décision du 19/12/2026 : à faire après la refonte visuelle et la v2. melonDS DS ne lit que la DS : il faut un second cœur libretro (basé sur Citra).

- [ ] **0. Essai séparé, sans toucher au launcher** : choisir le cœur 3DS (disponibilité, licence, état à vérifier à ce moment-là), le charger et afficher une image avec la carte graphique. Si l'essai échoue, on s'arrête là.
- [ ] **1. Rendu matériel** : accepter `SET_HW_RENDER` (OpenGL ou Vulkan, selon le cœur), refusé aujourd'hui, et le faire cohabiter avec `SDL_Renderer` et RmlUi. C'est le plus gros morceau ; le rendu logiciel reste pour la DS.
- [ ] **2. Plusieurs cœurs** : choisir le cœur selon la console du jeu (`corePath` unique aujourd'hui), options propres à chaque cœur.
- [ ] **3. Bibliothèque** : lire les `.3ds` / `.cci` / `.cxi` (titre, icône, code), indiquer la console sur la carte, filtrer par console.
- [ ] **4. Écrans** : tailles différentes (400 × 240 en haut, 320 × 240 en bas, tactile) → dispositions et `touchAreaFor` à revoir.
- [ ] **5. Entrées** : stick gauche analogique (croix seulement sur DS), ZL / ZR (à concilier avec R2 / L2, utilisés par le stylet).
- [ ] **6. Sauvegardes** : vérifier les états de ce cœur (taille, fiabilité) avant de garder « une sauvegarde par jeu, chargée au lancement ».
- Contraintes : copies de jeux déchiffrées en général, PC plus puissant que pour la DS.

---

## 5. Planning indicatif

| Phase | Contenu | Durée |
|---|---|---|
| 0 | Environnement (VS, vcpkg, cœur) | ½ j |
| 1 | Cœur libretro + vidéo | 2–3 j |
| 2 | Audio + cadence | 1–2 j |
| 3 | Entrées + stylet | 2–3 j |
| 4 | Sauvegardes + états **(MVP)** | 1–2 j |
| 5 | Bibliothèque | 1–2 j |
| 6 | Interface RmlUi | 4–6 j |
| 7 | Réglages + manette | 2 j |
| 8 | Finitions + distribution | 1–2 j |
| **Total** | | **≈ 15 à 23 jours** de travail effectif |

---

## 6. Pièges connus en C++ / libretro

| Piège | Parade |
|---|---|
| Accents illisibles dans les logs ou l'interface | Compiler avec `/utf-8` (déjà dans le CMake), et garder des chaînes UTF-8 partout |
| Plantage à la fermeture | Détruire le cœur (`unloadGame` + `deinit`) **avant** `SDL_Quit`, comme dans le squelette |
| Image en biais | Toujours passer le `pitch` du cœur à `SDL_UpdateTexture` |
| Le cœur exige OpenGL | Vérifier les logs, puis forcer le renderer logiciel via ses options |
| Deux jeux chargés à la suite qui plantent | Certains cœurs gèrent mal un 2e `retro_init` : décharger complètement la DLL entre deux jeux (détruire l'objet `LibretroCore` et en recréer un) |
| Pointeurs `const char*` invalides | Les chaînes renvoyées au cœur (dossiers, options) doivent vivre aussi longtemps que lui : stockées dans des `std::string` membres, jamais des temporaires |
| Options qui changent de nom entre versions du cœur | Ne pas coder les clés en dur : les lire dans les logs ou dans `core.options()` |
| Corruption d'un save state | Écriture dans un fichier temporaire puis renommage atomique |
| Le stylet vise à côté | Recalculer le rectangle de destination à chaque image (redimensionnement, changement de disposition) |

---

## 7. Ressources

- `third_party/libretro/libretro.h` : la référence de l'API (chaque commande `environment` y est documentée).
- **nanoarch** (GitHub) : frontend libretro minimal en C, idéal pour comparer avec ton code.
- **RetroArch** (GitHub) : pour voir comment une commande est gérée « pour de vrai ».
- **JesseTG/melonds-ds** (GitHub) : options et comportement du cœur.
- Documentation **SDL3** (wiki.libsdl.org), **RmlUi** (mikke89.github.io/RmlUiDoc) et **Dear ImGui** (exemples SDL3 du dépôt).

---

## 8. Méthode de travail

1. Garder en permanence le mode **ligne de commande** `ds-launcher.exe <rom>` : c'est ton banc de test le plus rapide, même une fois l'interface faite.
2. Toujours lancer en **Debug** avec la console visible pour lire les logs du cœur.
3. Une phase = une branche Git, puis un merge quand la validation est réussie.
4. Ne commencer l'interface (phase 6) qu'une fois le MVP (phase 4) stable.
