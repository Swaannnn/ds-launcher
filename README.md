# DS Launcher

Lanceur Windows pour jouer à ses jeux Nintendo DS sur PC, à la manette ou au clavier et à la souris.
C'est un frontend **libretro** en C++20 : il charge le cœur [melonDS DS](https://github.com/JesseTG/melonds-ds)
et affiche le jeu dans sa propre fenêtre.

Aucun jeu n'est fourni : utilisez vos propres fichiers `.nds`.

## Fonctionnalités

- Bibliothèque navigable à la manette : titres en français, icônes ou jaquettes, favoris, tri, temps de jeu
- Une sauvegarde par jeu, reprise au lancement ; menu pause (sauvegarder, volume, disposition des écrans)
- Écran tactile à la souris ou au stick droit ; disposition des boutons de la DS partout
- Plusieurs dispositions des deux écrans (dont « Paysage » pour les jeux tenus comme un livre)
- **Jouer à deux** entre deux PC (le sans-fil local de la DS passe par le réseau), par exemple Mario contre Luigi
- Statut Discord (jeu en cours), lancement avec Windows

## Compiler

Prérequis : Visual Studio 2022 (« Développement Desktop en C++ », avec CMake et vcpkg).

1. Télécharger le cœur melonDS DS pour Windows (`melondsds_libretro.dll`, depuis les
   [versions de melonDS DS](https://github.com/JesseTG/melonds-ds/releases)) et le placer dans `cores/`.
2. `.\build.ps1` (ou double-clic sur `build.bat`) : compile en Debug puis lance.
   Options : `-Release`, `-NoRun`, `-Clean`, `-Rom <chemin.nds>`.
3. `.\package.ps1` : prépare un dossier distribuable et son `.zip` dans `dist/`.

Les dépendances (SDL3, SDL3_image, RmlUi, nlohmann-json) sont installées par vcpkg (`vcpkg.json`).

## Documentation

- `PLAN.md` : architecture, état de chaque étape, problèmes connus, prochaines étapes
- `res/LISEZMOI.txt` : mode d'emploi pour les joueurs (joint au paquet)

## Licences

melonDS DS est sous licence GPL-3. SDL 3 et SDL_image : zlib. RmlUi : MIT.
Nintendo DS est une marque de Nintendo ; ce projet n'est ni affilié à Nintendo ni approuvé par Nintendo.
