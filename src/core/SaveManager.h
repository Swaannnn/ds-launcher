#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Sauvegarde (save state) d'un jeu : une seule par jeu, rangée dans :
//   saves/states/<code du jeu>_<nom de la ROM>/save.state
//   saves/states/<code du jeu>_<nom de la ROM>/save-<horodatage ms>.png  (miniature)
// (nom réduit à [A-Za-z0-9_-], ex. A2DP_New_Super_Mario_Bros_Europe_En_Fr_De_Es_It)
// La miniature change de nom à chaque sauvegarde : RmlUi garde les images en cache
// par chemin, un nouveau nom l'oblige à charger la nouvelle image.
class SaveManager {
public:
    // savesDir : dossier "saves" de l'application (sans '/' final).
    // Ne touche pas au disque : le dossier n'est créé qu'à la première écriture.
    SaveManager(const std::string& savesDir, const std::string& romPath, const std::string& gameCode);

    // Jusqu'à la v0.5 il y avait plusieurs emplacements (0.state = Auto, 1.state à 4.state).
    // Si la sauvegarde unique n'existe pas encore, on reprend l'état le plus récent.
    // Les autres anciens fichiers restent sur le disque.
    void migrateOldSlots() const;

    bool exists() const;
    int64_t savedAt() const;  // date (horodatage Unix) de la sauvegarde, 0 si elle n'existe pas
    // Chemin de la miniature relatif au dossier assets/ui/ (pour un <img> RmlUi), "" si aucune.
    std::string thumbnailUiPath() const;

    // Écrit la sauvegarde (fichier temporaire puis renommage), puis la miniature si
    // writeThumbnail est fourni (il reçoit le chemin où écrire le PNG).
    bool write(const std::vector<uint8_t>& data, const std::function<bool(const std::string&)>& writeThumbnail) const;
    bool read(std::vector<uint8_t>& data) const;

    const std::string& directory() const { return dir_; }

private:
    std::string statePath() const { return dir_ + "save.state"; }
    // Noms des PNG du dossier qui commencent par 'prefix' (ex. "save-")
    std::vector<std::string> thumbnailFiles(const std::string& prefix) const;

    std::string dir_;         // dossier des sauvegardes de ce jeu, avec '/' final
    std::string folderName_;  // nom de ce dossier (ASCII)
};
