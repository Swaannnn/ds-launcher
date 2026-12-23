#pragma once
#include <string>
#include <string_view>

// Jeux qui ont un mode à deux consoles et qui ont été essayés avec DS Launcher. Le bouton
// « Jouer à deux » n'est proposé que pour eux : la plupart des jeux DS n'ont pas de
// sans-fil local, et un jeu non essayé peut ne pas marcher.
// Pour ajouter un jeu : l'essayer à deux, puis ajouter une ligne à kMultiplayerGames.
// Clé : les 3 premières lettres du code du jeu, communes à toutes les régions
// (A2DP = New Super Mario Bros. européen, A2DE = américain...).
struct MultiplayerGame {
    std::string_view code;  // 3 premières lettres du code du jeu
    std::string_view mode;  // ce qu'on peut faire à deux
};

inline constexpr MultiplayerGame kMultiplayerGames[] = {
    {"A2D", "Mario contre Luigi, mini-jeux"},  // New Super Mario Bros.
};

// nullptr si ce jeu n'a pas de mode à deux connu
inline const MultiplayerGame* findMultiplayerGame(const std::string& gameCode) {
    if (gameCode.size() < 3) return nullptr;
    const std::string_view prefix = std::string_view(gameCode).substr(0, 3);
    for (const MultiplayerGame& g : kMultiplayerGames)
        if (g.code == prefix) return &g;
    return nullptr;
}
