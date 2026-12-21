#pragma once
#include <SDL3/SDL.h>

#include <fstream>
#include <string>
#include <unordered_map>
#include <nlohmann/json.hpp>

#include "app/Utf8Path.h"

// Jeux qui ont un mode à deux consoles (assets/multiplayer.json). Le bouton « Jouer à
// deux » n'est proposé que pour eux : la plupart des jeux DS n'ont pas de sans-fil local.
// Clé : les 3 premières lettres du code du jeu, communes à toutes les régions
// (A2DP = New Super Mario Bros. européen, A2DE = américain...).
class MultiplayerGames {
public:
    struct Game {
        std::string mode;     // ce qu'on peut faire à deux (« Mario contre Luigi, mini-jeux »)
        bool tested = false;  // déjà essayé avec DS Launcher
    };

    void load(const std::string& file) {
        games_.clear();
        std::ifstream in(toPath(file));
        if (!in) {
            SDL_Log("[réseau] %s introuvable : aucun jeu à deux proposé", file.c_str());
            return;
        }
        const nlohmann::json j = nlohmann::json::parse(in, nullptr, false);  // false : pas d'exception
        if (j.is_discarded() || !j.contains("games") || !j["games"].is_object()) {
            SDL_Log("[réseau] %s illisible : aucun jeu à deux proposé", file.c_str());
            return;
        }
        for (const auto& [id, g] : j["games"].items()) {
            if (id.size() != 3 || !g.is_object()) continue;
            games_[id] = {g.value("mode", std::string()), g.value("tested", false)};
        }
        SDL_Log("[réseau] %zu jeux avec un mode à deux connus", games_.size());
    }

    // nullptr si ce jeu n'a pas de mode à deux connu
    const Game* find(const std::string& gameCode) const {
        if (gameCode.size() < 3) return nullptr;
        auto it = games_.find(gameCode.substr(0, 3));
        return it == games_.end() ? nullptr : &it->second;
    }

private:
    std::unordered_map<std::string, Game> games_;
};
