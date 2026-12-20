#include "library/Library.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <unordered_map>
#include <nlohmann/json.hpp>

#include "app/Config.h"
#include "app/Utf8Path.h"
#include "library/NdsRom.h"

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

// Tri "naturel" sans tenir compte de la casse : "Jeu 2" avant "Jeu 10".
// (Les lettres accentuées UTF-8 sont comparées octet par octet : suffisant ici.)
bool naturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[j];
        if (std::isdigit(ca) && std::isdigit(cb)) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && std::isdigit((unsigned char)a[i2])) ++i2;
            while (j2 < b.size() && std::isdigit((unsigned char)b[j2])) ++j2;
            unsigned long long na = std::stoull(a.substr(i, std::min<size_t>(i2 - i, 18)));
            unsigned long long nb = std::stoull(b.substr(j, std::min<size_t>(j2 - j, 18)));
            if (na != nb) return na < nb;
            i = i2; j = j2;
            continue;
        }
        int la = std::tolower(ca), lb = std::tolower(cb);
        if (la != lb) return la < lb;
        ++i; ++j;
    }
    return a.size() - i < b.size() - j;
}

GameEntry entryFromJson(const json& g) {
    GameEntry e;
    e.path = g.value("path", "");
    e.gameCode = g.value("gameCode", "");
    e.name = g.value("name", "");
    e.publisher = g.value("publisher", "");
    e.iconFile = g.value("iconFile", "");
    e.fileSize = g.value("fileSize", (int64_t)0);
    e.fileTime = g.value("fileTime", (int64_t)0);
    e.playSeconds = g.value("playSeconds", (int64_t)0);
    e.lastPlayed = g.value("lastPlayed", (int64_t)0);
    e.screenLayout = g.value("screenLayout", "");
    e.favorite = g.value("favorite", false);
    return e;
}

json entryToJson(const GameEntry& g) {
    return {
        {"path", g.path}, {"gameCode", g.gameCode}, {"name", g.name},
        {"publisher", g.publisher}, {"iconFile", g.iconFile},
        {"fileSize", g.fileSize}, {"fileTime", g.fileTime},
        {"playSeconds", g.playSeconds}, {"lastPlayed", g.lastPlayed},
        {"screenLayout", g.screenLayout}, {"favorite", g.favorite},
    };
}

}  // namespace

Library::Library(const Paths& paths) : paths_(paths) { loadCache(); }

GameEntry* Library::find(const std::string& path) {
    for (auto& g : games_) if (g.path == path) return &g;
    return nullptr;
}

void Library::scan(const std::string& romDirectory) {
    // Tout ce qu'on connaît déjà (jeux affichés + historique) sert de cache.
    // Les entrées réutilisées sont retirées de 'known' ; ce qui reste à la fin
    // part dans l'historique (si le jeu a déjà été joué).
    std::unordered_map<std::string, GameEntry> known;
    for (auto& g : history_) known[g.path] = std::move(g);
    for (auto& g : games_) known[g.path] = std::move(g);
    history_.clear();
    games_.clear();

    std::vector<GameEntry> found;
    std::error_code ec;
    fs::path root = toPath(romDirectory);
    if (!fs::is_directory(root, ec)) {
        SDL_Log("[library] dossier introuvable : %s", romDirectory.c_str());
        keepHistory(known);
        saveCache();
        return;
    }

    int added = 0;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string ext = fromPath(it->path().extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (ext != ".nds") continue;

        std::string path = fromPath(it->path());
        int64_t size = (int64_t)it->file_size(ec);
        int64_t time = (int64_t)it->last_write_time(ec).time_since_epoch().count();

        // Déjà connue et inchangée : on réutilise le cache
        auto k = known.find(path);
        if (k != known.end() && k->second.fileSize == size && k->second.fileTime == time) {
            found.push_back(std::move(k->second));
            known.erase(k);
            continue;
        }

        auto info = NdsRom::read(path);
        if (!info) {
            SDL_Log("[library] ROM illisible ignorée : %s", path.c_str());
            continue;
        }
        if (k == known.end()) {
            // Nouveau chemin : c'est peut-être une ROM déplacée (même code de jeu, même taille)
            k = std::find_if(known.begin(), known.end(), [&](const auto& kv) {
                return kv.second.gameCode == info->gameCode && kv.second.fileSize == size;
            });
        }
        GameEntry e;
        if (k != known.end()) {  // fichier modifié ou déplacé : on garde les statistiques
            e.playSeconds = k->second.playSeconds;
            e.lastPlayed = k->second.lastPlayed;
            e.screenLayout = k->second.screenLayout;
            e.favorite = k->second.favorite;
            known.erase(k);
        }
        e.path = path;
        e.gameCode = info->gameCode;
        e.name = info->displayName(NdsRom::French);
        if (e.name.empty()) e.name = fromPath(it->path().stem());
        e.publisher = info->publisher(NdsRom::French);
        e.fileSize = size;
        e.fileTime = time;
        if (info->hasIcon) e.iconFile = writeIcon(e, info->iconRGBA.data());
        found.push_back(std::move(e));
        ++added;
    }

    std::sort(found.begin(), found.end(), [](const GameEntry& a, const GameEntry& b) { return naturalLess(a.name, b.name); });
    games_ = std::move(found);
    keepHistory(known);
    SDL_Log("[library] %zu jeux (%d nouveaux ou modifiés) dans %s", games_.size(), added, romDirectory.c_str());
    saveCache();
}

void Library::keepHistory(std::unordered_map<std::string, GameEntry>& leftovers) {
    for (auto& kv : leftovers)
        if (kv.second.lastPlayed > 0 || kv.second.playSeconds > 0 || kv.second.favorite)
            history_.push_back(std::move(kv.second));
}

void Library::setFavorite(const std::string& path, bool favorite) {
    if (GameEntry* g = find(path)) {
        g->favorite = favorite;
        saveCache();
    }
}

void Library::setScreenLayout(const std::string& path, const std::string& layout) {
    if (GameEntry* g = find(path)) {
        g->screenLayout = layout;
        saveCache();
    }
}

void Library::recordSession(const std::string& path, int64_t seconds) {
    if (GameEntry* g = find(path)) {
        g->playSeconds += seconds;
        g->lastPlayed = (int64_t)std::time(nullptr);
        saveCache();
    }
}

// Enregistre l'icône 32x32 agrandie x4 (pixels nets) en PNG dans cache/icons/.
std::string Library::writeIcon(const GameEntry& entry, const uint32_t* rgba) const {
    constexpr int kScale = 4, kSize = 32 * kScale;
    std::vector<uint32_t> big(kSize * kSize);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x)
            big[y * kSize + x] = rgba[(y / kScale) * 32 + (x / kScale)];

    // Nom unique : code du jeu + empreinte du chemin (deux ROMs peuvent avoir le même code)
    char name[64];
    SDL_snprintf(name, sizeof(name), "%s_%08x.png", entry.gameCode.c_str(),
                 (unsigned)(std::hash<std::string>{}(entry.path) & 0xFFFFFFFFu));

    SDL_Surface* s = SDL_CreateSurfaceFrom(kSize, kSize, SDL_PIXELFORMAT_RGBA32, big.data(), kSize * 4);
    if (!s) return "";
    std::string file = paths_.cache + "icons/" + name;
    bool ok = IMG_SavePNG(s, file.c_str());
    SDL_DestroySurface(s);
    if (!ok) {
        SDL_Log("[library] icône non enregistrée (%s)", SDL_GetError());
        return "";
    }
    return name;
}

void Library::loadCache() {
    std::ifstream in(toPath(paths_.cache + "library.json"));
    if (!in) return;
    try {
        json j = json::parse(in);
        for (auto& g : j.at("games")) {
            GameEntry e = entryFromJson(g);
            if (!e.path.empty()) games_.push_back(std::move(e));
        }
        // "history" est absent des caches créés avant la v0.3 : liste vide par défaut
        for (auto& g : j.value("history", json::array())) {
            GameEntry e = entryFromJson(g);
            if (!e.path.empty()) history_.push_back(std::move(e));
        }
    } catch (const std::exception& e) {
        SDL_Log("[library] cache illisible, il sera reconstruit (%s)", e.what());
        games_.clear();
        history_.clear();
    }
}

void Library::saveCache() const {
    json games = json::array(), history = json::array();
    for (const auto& g : games_) games.push_back(entryToJson(g));
    for (const auto& g : history_) history.push_back(entryToJson(g));

    // Écriture dans un fichier temporaire puis renommage : jamais de cache à moitié écrit
    std::string file = paths_.cache + "library.json";
    {
        std::ofstream out(toPath(file + ".tmp"));
        out << json{{"version", 1}, {"games", games}, {"history", history}}.dump(2) << '\n';
    }
    std::error_code ec;
    fs::rename(toPath(file + ".tmp"), toPath(file), ec);
}
