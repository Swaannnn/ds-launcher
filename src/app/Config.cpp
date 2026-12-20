#include "app/Config.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

#include "app/Utf8Path.h"
#include "core/ScreenLayout.h"

namespace fs = std::filesystem;
using json = nlohmann::json;

Paths Paths::fromBase(const std::string& baseIn) {
    std::string base = baseIn;
    for (char& c : base) if (c == '\\') c = '/';
    if (!base.empty() && base.back() != '/') base += '/';

    Paths p;
    p.base = base;
    p.assets = base + "assets/";
    p.cores = base + "cores/";
    p.system = base + "system";
    p.saves = base + "saves";
    p.cache = base + "cache/";
    p.settings = base + "settings.json";
    p.covers = base + "covers/";

    std::error_code ec;
    fs::create_directories(toPath(p.system), ec);
    fs::create_directories(toPath(p.saves), ec);
    fs::create_directories(toPath(p.cache + "icons"), ec);
    fs::create_directories(toPath(p.covers), ec);
    return p;
}

Config Config::loadOrCreate(const Paths& paths) {
    Config c;
    c.romDirectory = paths.base + "roms";
#ifdef _WIN32
    c.corePath = paths.cores + "melondsds_libretro.dll";
#else
    c.corePath = paths.cores + "melondsds_libretro.so";
#endif

    const std::string defaultCore = c.corePath;
    std::ifstream in(toPath(paths.settings));
    if (!in) {
        std::error_code ec;
        fs::create_directories(toPath(c.romDirectory), ec);
        c.save(paths);
        SDL_Log("[config] settings.json créé : %s", paths.settings.c_str());
        return c;
    }
    try {
        json j = json::parse(in);
        c.romDirectory = j.value("romDirectory", c.romDirectory);
        c.corePath = j.value("corePath", c.corePath);
        c.fullscreen = j.value("fullscreen", c.fullscreen);
        c.maximized = j.value("maximized", c.maximized);
        c.windowWidth = j.value("windowWidth", c.windowWidth);
        c.windowHeight = j.value("windowHeight", c.windowHeight);
        c.volume = std::clamp(j.value("volume", c.volume), 0, 100);
        c.screenLayout = validScreenLayout(j.value("screenLayout", c.screenLayout));
        c.librarySort = j.value("librarySort", c.librarySort);
        if (c.librarySort != "recent" && c.librarySort != "playtime") c.librarySort = "name";
        c.uiSounds = j.value("uiSounds", c.uiSounds);
        c.discordStatus = j.value("discordStatus", c.discordStatus);
        c.playerName = j.value("playerName", c.playerName);
        c.netplayAddress = j.value("netplayAddress", c.netplayAddress);
    } catch (const std::exception& e) {
        SDL_Log("[config] settings.json invalide (%s) : valeurs par défaut utilisées", e.what());
    }
    // Dossier du launcher déplacé (ou copié sur un autre PC) : le chemin enregistré ne mène
    // plus au cœur, mais celui de cores/ à côté de l'exe existe → on le prend.
    std::error_code ec;
    if (c.corePath != defaultCore && !fs::is_regular_file(toPath(c.corePath), ec) &&
        fs::is_regular_file(toPath(defaultCore), ec)) {
        SDL_Log("[config] cœur introuvable (%s) : celui de cores/ est utilisé", c.corePath.c_str());
        c.corePath = defaultCore;
    }
    return c;
}

void Config::save(const Paths& paths) const {
    json j = {
        {"romDirectory", romDirectory},
        {"corePath", corePath},
        {"fullscreen", fullscreen},
        {"maximized", maximized},
        {"windowWidth", windowWidth},
        {"windowHeight", windowHeight},
        {"volume", volume},
        {"screenLayout", screenLayout},
        {"librarySort", librarySort},
        {"uiSounds", uiSounds},
        {"discordStatus", discordStatus},
        {"playerName", playerName},
        {"netplayAddress", netplayAddress},
    };
    // Fichier temporaire puis renommage : jamais de réglages à moitié écrits
    {
        std::ofstream out(toPath(paths.settings + ".tmp"));
        out << j.dump(2) << '\n';
        if (!out) {
            SDL_Log("[config] écriture de settings.json impossible");
            return;
        }
    }
    std::error_code ec;
    fs::rename(toPath(paths.settings + ".tmp"), toPath(paths.settings), ec);
    if (ec) SDL_Log("[config] settings.json non remplacé : %s", ec.message().c_str());
}
