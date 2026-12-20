#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

// Identifiant de l'application Discord du launcher (« Application ID » / « Client ID » sur
// https://discord.com/developers/applications). Ce n'est pas un secret. Le nom donné à
// l'application là-bas est celui que Discord affiche. Vide = statut Discord désactivé.
inline constexpr const char* kDiscordAppId = "1583917069811065036";

// Statut Discord (« Rich Presence ») : montre le jeu en cours sur le profil du joueur.
//
// Discord écoute sur un tube nommé de Windows (\\.\pipe\discord-ipc-0 à 9) : on y envoie
// du JSON, sans passer par Internet ni par une bibliothèque. Tout se fait dans un fil
// séparé : Discord fermé, lent ou planté ne ralentit jamais le jeu.
// (Sur un autre système que Windows : sans effet.)
class DiscordPresence {
public:
    explicit DiscordPresence(std::string appId, std::string pipePrefix = "\\\\.\\pipe\\discord-ipc-");
    ~DiscordPresence();
    DiscordPresence(const DiscordPresence&) = delete;
    DiscordPresence& operator=(const DiscordPresence&) = delete;

    // Affiche ce jeu, avec le temps écoulé depuis maintenant. Rend la main tout de suite.
    void setGame(const std::string& title);
    // Retire le statut (retour à la bibliothèque).
    void clear();

private:
    struct Game {
        std::string title;
        int64_t startedAt = 0;  // horodatage Unix, en secondes
    };

    // --- Fil de travail (tout ce qui suit n'est utilisé que par lui)
    void run();
    int step(const Game& game, uint64_t version);  // renvoie l'attente avant le prochain passage (ms)
    bool connect();
    void disconnect();
    bool send(uint32_t opcode, const std::string& json);
    bool receive();  // lit les réponses arrivées ; false = connexion perdue
    void handleMessage(uint32_t opcode, const std::string& text);

    const std::string appId_, pipePrefix_;
    void* pipe_ = nullptr;        // HANDLE du tube, nullptr = pas connecté
    bool ready_ = false;          // Discord a accepté la connexion
    uint64_t sentVersion_ = 0;    // dernière demande envoyée
    bool refused_ = false;        // Discord a fermé la porte (identifiant inconnu...)
    uint64_t refusedVersion_ = 0; // demande pendant laquelle Discord nous a refusés : on n'insiste pas
    uint64_t missingVersion_ = 0; // demande pour laquelle « Discord absent » est déjà dans le journal

    // --- Partagé avec le fil principal, protégé par mutex_
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Game> wanted_;  // jeu à afficher, ou rien
    uint64_t version_ = 0;        // augmente à chaque demande
    bool stop_ = false;

    std::thread thread_;  // démarré au premier jeu
};
