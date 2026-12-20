#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct Paths;

// Un jeu de la bibliothèque.
struct GameEntry {
    std::string path;          // chemin complet de la ROM (UTF-8)
    std::string gameCode;      // "ADME"
    std::string name;          // titre affiché (FR si dispo)
    std::string publisher;     // éditeur (dernière ligne du banner)
    std::string iconFile;      // nom du PNG dans cache/icons/ (vide si pas d'icône)
    int64_t fileSize = 0;
    int64_t fileTime = 0;      // date de modification (pour invalider le cache)
    int64_t playSeconds = 0;   // temps de jeu cumulé
    int64_t lastPlayed = 0;    // horodatage Unix de la dernière partie (0 = jamais)
    std::string screenLayout;  // disposition des écrans choisie pour ce jeu (vide = celle des réglages)
    bool favorite = false;     // affiché en tête de la bibliothèque, avec une étoile
};

// Scanne le dossier des ROMs et garde un cache dans cache/library.json.
class Library {
public:
    explicit Library(const Paths& paths);

    // Parcourt romDirectory (récursivement). Les ROMs déjà connues et inchangées
    // ne sont pas relues ; leurs statistiques (temps de jeu...) sont conservées,
    // même si la ROM a été déplacée (reconnue par code du jeu + taille).
    void scan(const std::string& romDirectory);

    std::vector<GameEntry>& games() { return games_; }
    GameEntry* find(const std::string& path);

    // Ajoute du temps de jeu à une entrée et sauvegarde le cache.
    void recordSession(const std::string& path, int64_t seconds);

    // Retient la disposition des écrans choisie pour un jeu et sauvegarde le cache.
    void setScreenLayout(const std::string& path, const std::string& layout);

    // Ajoute ou retire un jeu des favoris et sauvegarde le cache.
    void setFavorite(const std::string& path, bool favorite);

private:
    void loadCache();
    void saveCache() const;
    void keepHistory(std::unordered_map<std::string, GameEntry>& leftovers);  // garde les jeux déjà joués
    std::string writeIcon(const GameEntry& entry, const uint32_t* rgba32x32) const;

    const Paths& paths_;
    std::vector<GameEntry> games_;
    // Jeux déjà joués mais absents du dossier actuel (autre dossier, ROM déplacée...) :
    // on garde leurs statistiques pour les retrouver si la ROM réapparaît.
    std::vector<GameEntry> history_;
};
