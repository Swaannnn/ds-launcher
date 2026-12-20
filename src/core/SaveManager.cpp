#include "core/SaveManager.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <filesystem>

#include "app/Utf8Path.h"

namespace fs = std::filesystem;

namespace {

// Nom de dossier sûr : lettres, chiffres, '-' et '_' uniquement, comme les icônes du cache.
// RmlUi fait passer le chemin des images par sa classe URL puis l'ouvre avec fopen :
// les accents (fopen sous Windows) et les espaces, parenthèses ou virgules (URL)
// empêchent l'affichage de la miniature. Les autres caractères deviennent '_' (un seul de suite).
std::string safeFolderName(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
        if (ok) out += (char)c;
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    if (out.size() > 80) out.resize(80);
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "jeu" : out;
}

const char* const kThumbPrefix = "save-";

}  // namespace

SaveManager::SaveManager(const std::string& savesDir, const std::string& romPath, const std::string& gameCode) {
    const std::string stem = fromPath(toPath(romPath).stem());
    folderName_ = safeFolderName((gameCode.empty() ? std::string("XXXX") : gameCode) + "_" + stem);
    dir_ = savesDir + "/states/" + folderName_ + "/";
}

void SaveManager::migrateOldSlots() const {
    if (exists()) return;
    std::error_code ec;

    // L'état le plus récent : c'est là que le joueur en était (Auto = 0, manuels = 1 à 4)
    int best = -1;
    fs::file_time_type bestTime{};
    for (int slot = 0; slot <= 4; ++slot) {
        const auto t = fs::last_write_time(toPath(dir_ + std::to_string(slot) + ".state"), ec);
        if (ec) continue;  // emplacement absent
        if (best < 0 || t > bestTime) { best = slot; bestTime = t; }
    }
    if (best < 0) return;

    // Le renommage garde la date du fichier : l'interface affiche la vraie date de la sauvegarde
    fs::rename(toPath(dir_ + std::to_string(best) + ".state"), toPath(statePath()), ec);
    if (ec) {
        SDL_Log("[états] reprise de l'emplacement %d impossible (%s)", best, ec.message().c_str());
        return;
    }
    // Miniature : "<slot>-<horodatage>.png" devient "save-<horodatage>.png"
    const std::string prefix = std::to_string(best) + "-";
    for (const std::string& name : thumbnailFiles(prefix))
        fs::rename(toPath(dir_ + name), toPath(dir_ + kThumbPrefix + name.substr(prefix.size())), ec);
    SDL_Log("[états] ancien emplacement %d repris comme sauvegarde du jeu", best);
}

std::vector<std::string> SaveManager::thumbnailFiles(const std::string& prefix) const {
    std::vector<std::string> names;
    std::error_code ec;
    for (auto it = fs::directory_iterator(toPath(dir_), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = fromPath(it->path().filename());
        if (name.rfind(prefix, 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".png") == 0)
            names.push_back(name);
    }
    return names;
}

std::string SaveManager::thumbnailUiPath() const {
    std::vector<std::string> names = thumbnailFiles(kThumbPrefix);
    if (names.empty()) return "";
    // assets/ui/ -> ../../ = dossier de l'exe, qui contient saves/
    return "../../saves/states/" + folderName_ + "/" + names.back();
}

bool SaveManager::exists() const {
    std::error_code ec;
    return fs::is_regular_file(toPath(statePath()), ec);
}

int64_t SaveManager::savedAt() const {
    std::error_code ec;
    auto t = fs::last_write_time(toPath(statePath()), ec);
    if (ec) return 0;
    auto sys = std::chrono::clock_cast<std::chrono::system_clock>(t);
    return std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
}

bool SaveManager::write(const std::vector<uint8_t>& data,
                        const std::function<bool(const std::string&)>& writeThumbnail) const {
    std::error_code ec;
    fs::create_directories(toPath(dir_), ec);
    if (ec) SDL_Log("[états] dossier non créé (%s) : %s", ec.message().c_str(), dir_.c_str());

    // Fichier temporaire puis renommage : la sauvegarde existante n'est jamais à moitié écrasée
    const std::string file = statePath();
    if (!SDL_SaveFile((file + ".tmp").c_str(), data.data(), data.size())) {
        SDL_Log("[états] écriture impossible : %s", SDL_GetError());
        return false;
    }
    fs::rename(toPath(file + ".tmp"), toPath(file), ec);
    if (ec) {
        SDL_Log("[états] renommage impossible (%s) : %s", ec.message().c_str(), file.c_str());
        return false;
    }

    // Miniature : nouveau nom à chaque fois, puis suppression des anciennes.
    // Un échec ici n'annule pas la sauvegarde.
    if (writeThumbnail) {
        const std::vector<std::string> old = thumbnailFiles(kThumbPrefix);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string png = dir_ + kThumbPrefix + std::to_string(ms) + ".png";
        if (writeThumbnail(png + ".tmp")) {
            fs::rename(toPath(png + ".tmp"), toPath(png), ec);
            if (!ec)
                for (const std::string& name : old) fs::remove(toPath(dir_ + name), ec);
        }
    }
    return true;
}

bool SaveManager::read(std::vector<uint8_t>& data) const {
    size_t size = 0;
    void* buf = SDL_LoadFile(statePath().c_str(), &size);
    if (!buf) {
        SDL_Log("[états] lecture impossible : %s", SDL_GetError());
        return false;
    }
    data.assign(static_cast<uint8_t*>(buf), static_cast<uint8_t*>(buf) + size);
    SDL_free(buf);
    return true;
}
