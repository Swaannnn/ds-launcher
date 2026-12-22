#pragma once
#include <cstdint>
#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <functional>
#include <string>
#include <vector>

#include "net/NetplayRequest.h"

// Adresse IPv4 de ce PC à donner à l'autre joueur.
struct LocalAddress {
    std::string ip;    // ex. "192.168.1.20"
    std::string kind;  // « réseau local », « Tailscale » ou « Internet »
};
// Adresses des cartes réseau actives (sans les cartes virtuelles sans passerelle, sauf Tailscale).
std::vector<LocalAddress> localAddresses();

// Ce que donne un délai aller-retour pour le sans-fil DS. Mesuré avec New Super Mario Bros.
// (Mario contre Luigi) : 10 ms = pleine vitesse, 24 ms = 62 %, 60 ms = 6 %.
enum class DelayQuality { Good, Slow, TooSlow };
inline DelayQuality delayQuality(int ms) {
    return ms <= 12 ? DelayQuality::Good : ms <= 20 ? DelayQuality::Slow : DelayQuality::TooSlow;
}

// Partie à deux entre deux launchers (le « sans-fil local » de la DS, par le réseau).
//
// Le cœur melonDS DS émule la puce sans-fil de la console. Il ne sait pas joindre l'autre
// joueur : il confie ses paquets au launcher (interface libretro « netpacket ») et c'est
// cette classe qui les transporte en UDP jusqu'à l'autre launcher.
//
//   Hôte   : identifiant 0. Écoute sur un port, accepte un seul invité (identifiant 1).
//   Invité : envoie « Bonjour » à l'hôte chaque seconde jusqu'à sa réponse.
// Les deux doivent avoir le même jeu (code du jeu vérifié) et des pseudos différents
// (le cœur en déduit l'adresse MAC de chaque console : deux pareilles ne se voient pas).
//
// UDP plutôt que TCP : le cœur attend les réponses au plus 25 ms et préfère perdre un
// paquet qu'attendre son renvoi. Il n'envoie d'ailleurs que des paquets « non fiables ».
class NetSession {
public:
    // Liens vers le cœur (LibretroCore), renseignés par GameScene.
    struct CoreHooks {
        std::function<void(uint16_t ownId)> start;  // session démarrée (hôte : 0, invité : 1)
        std::function<void(const void* data, size_t size, uint16_t from)> receive;
        std::function<void()> stop;                   // invité : plus de session
        std::function<void(uint16_t id)> connected;     // hôte : un joueur arrive
        std::function<void(uint16_t id)> disconnected;  // hôte : le joueur est parti
    };

    NetSession(NetplayRequest request, std::string gameCode, std::string playerName);
    ~NetSession();
    NetSession(const NetSession&) = delete;
    NetSession& operator=(const NetSession&) = delete;

    // Ouvre le socket. En cas d'échec, 'error' explique pourquoi (pour le joueur).
    bool open(std::string& error);

    // À chaque image, avant retro_run : connexion, réception, présence de l'autre joueur.
    void update();

    // Appelées par le cœur pendant retro_run (via LibretroCore).
    void send(const void* data, size_t size, uint16_t to);
    void receiveAll();

    bool connected() const { return peer_; }  // l'autre joueur est là
    const std::string& peerName() const { return peerName_; }
    // Délai aller-retour avec l'autre joueur, en ms (-1 : pas encore mesuré). Mesuré chaque seconde.
    int delayMs() const { return delayMs_; }
    int delayMeasures() const { return (int)delaySamples_.size(); }  // mesures prises en compte (5 au plus)
    std::string stateText() const;            // une phrase pour le joueur

    CoreHooks core;
    std::function<void(const std::string& message)> onStatus;  // messages à afficher

private:
    void sendRaw(uint8_t type, const void* payload, size_t size, uint32_t ip, uint16_t port);
    void sendNow(const std::vector<uint8_t>& datagram, uint32_t ip, uint16_t port);
    void flushDelayed();  // tests : envoie les paquets retenus dont l'heure est venue
    void sendToPeer(uint8_t type, const void* payload = nullptr, size_t size = 0);
    void handle(const uint8_t* data, size_t size, uint32_t ip, uint16_t port);
    void handleAsHost(uint8_t type, const uint8_t* payload, size_t size, uint32_t ip, uint16_t port);
    void handleAsGuest(uint8_t type, const uint8_t* payload, size_t size);
    bool handleDelay(uint8_t type, const uint8_t* payload, size_t size);  // Ping / Pong
    void peerLost(const std::string& why);
    void status(const std::string& message);

    NetplayRequest request_;
    std::string gameCode_, name_, peerName_;
    uint16_t port_ = 0;

    uintptr_t socket_ = ~uintptr_t(0);  // SOCKET Windows (INVALID_SOCKET tant que fermé)
    bool wsaStarted_ = false;

    uint32_t hostIp_ = 0;  // invité : adresse de l'hôte (ordre réseau)
    bool peer_ = false;    // connecté à l'autre joueur
    uint32_t peerIp_ = 0;
    uint16_t peerPort_ = 0;
    bool coreStarted_ = false;
    bool refused_ = false;  // invité : l'hôte a refusé (pas le même jeu...) : on n'insiste pas

    uint64_t lastSentMs_ = 0, lastReceivedMs_ = 0, lastHelloMs_ = 0, lastPingMs_ = 0;
    std::deque<uint32_t> delaySamples_;  // dernières mesures (microsecondes)
    int delayMs_ = -1;
    unsigned delayCount_ = 0;
    bool tooBigLogged_ = false, badVersionLogged_ = false;
    std::vector<uint8_t> out_;

    // Réception sur un fil à part (receiveLoop) : il répond aux Ping tout de suite et note
    // l'heure d'arrivée exacte des Pong. Lus une fois par image, le délai serait faussé
    // d'environ 16 ms. Les paquets reçus attendent dans inbox_ que receiveAll() les traite.
    struct Received {
        std::vector<uint8_t> data;
        uint32_t ip;
        uint16_t port;
        int64_t rttUs;  // Pong : délai mesuré à l'arrivée (-1 sinon)
    };
    void receiveLoop();
    std::thread receiver_;
    std::atomic<bool> stopReceiver_{false};
    std::mutex inboxMutex_;
    std::vector<Received> inbox_, inboxWork_;
    int64_t pendingRttUs_ = -1;  // délai du Pong en cours de traitement (handleDelay)

    // Tests seulement : délai ajouté à chaque envoi (variable d'environnement DSL_LATENCE_MS),
    // pour imiter une partie par Internet entre deux launchers du même PC.
    struct Delayed {
        uint64_t due;
        std::vector<uint8_t> datagram;
        uint32_t ip;
        uint16_t port;
    };
    uint32_t latencyMs_ = 0;
    std::deque<Delayed> delayed_;
    std::mutex delayedMutex_;  // delayed_ est rempli par les deux fils
};
