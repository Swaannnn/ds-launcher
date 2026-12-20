#pragma once
#include <string>

// Chemins de l'application. Tout vit à côté de l'exécutable.
struct Paths {
    std::string base;      // dossier de l'exe, avec '/' final
    std::string assets;    // base + "assets/"
    std::string cores;     // base + "cores/"
    std::string system;    // base + "system"   (sans '/' final : donné tel quel au cœur)
    std::string saves;     // base + "saves"
    std::string cache;     // base + "cache/"
    std::string covers;    // base + "covers/" : jaquettes <code du jeu>.png, facultatives
    std::string settings;  // base + "settings.json"

    static Paths fromBase(const std::string& base);
};

// Réglages utilisateur (settings.json, créé au premier lancement).
struct Config {
    std::string romDirectory;
    std::string corePath;
    bool fullscreen = false;  // bibliothèque en plein écran (F11) ; les jeux sont toujours en plein écran
    bool maximized = true;    // fenêtre agrandie : elle occupe tout l'écran, barre des tâches comprise
    int windowWidth = 1280;   // taille de la fenêtre « normale » (ni agrandie ni plein écran)
    int windowHeight = 800;
    int volume = 100;  // volume du jeu, de 0 (muet) à 100 %
    // Disposition des écrans des jeux qui n'ont pas la leur (voir core/ScreenLayout.h)
    std::string screenLayout = "top-bottom";
    // Ordre des jeux dans la bibliothèque : "name" (A-Z), "recent" (dernière partie), "playtime" (temps de jeu)
    std::string librarySort = "name";
    bool uiSounds = true;  // petits sons quand on navigue dans les menus
    bool discordStatus = true;  // montrer le jeu en cours sur Discord (app/DiscordPresence.h)
    // Pseudo pour les parties à deux (vide : « Joueur 1 » pour l'hôte, « Joueur 2 » pour l'invité).
    // Les deux joueurs doivent en avoir un différent (voir net/NetSession.h).
    std::string playerName;
    std::string netplayAddress;  // dernière adresse d'hôte saisie (« Rejoindre »), avec « :port » éventuel

    // Charge le fichier ; s'il n'existe pas, le crée avec les valeurs par défaut.
    static Config loadOrCreate(const Paths& paths);
    void save(const Paths& paths) const;
};
