#include "net/NetSession.h"

#include <SDL3/SDL.h>

#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <iphlpapi.h>
#ifndef SIO_UDP_CONNRESET  // selon la version du SDK Windows, absent de mstcpip.h
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#endif

namespace {
// Chaque datagramme commence par 6 octets : "DSLN", version, type.
constexpr char kMagic[4] = {'D', 'S', 'L', 'N'};
constexpr uint8_t kProtocolVersion = 1;
constexpr size_t kHeaderSize = 6;
constexpr size_t kMaxDatagram = 65507;  // taille maximale d'un datagramme UDP (IPv4)

enum Type : uint8_t {
    Hello = 1,    // invité -> hôte : code du jeu (4 octets) + pseudo
    Welcome = 2,  // hôte -> invité : pseudo de l'hôte
    Refuse = 3,   // hôte -> invité : raison (1 octet)
    Data = 4,     // paquet du cœur
    Ping = 5,     // chaque seconde : « je suis toujours là » + heure d'envoi (4 octets)
    Pong = 7,     // réponse à Ping : son heure d'envoi, renvoyée telle quelle (mesure du délai)
    Bye = 6,      // départ
};
enum Reason : uint8_t { OtherGame = 1, Full = 2, SameName = 3 };

constexpr uint64_t kHelloEveryMs = 1000;
constexpr uint64_t kPingEveryMs = 1000;
constexpr uint64_t kTimeoutMs = 6000;  // sans nouvelles depuis 6 s : l'autre joueur est parti
constexpr size_t kMaxNameBytes = 64;

#ifdef _WIN32
// Adresse IPv4 (ordre réseau) écrite "192.168.1.20"
std::string ipText(uint32_t ip) {
    in_addr a{};
    a.s_addr = ip;
    char text[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &a, text, sizeof(text));
    return text;
}

std::string addressText(uint32_t ip, uint16_t port) { return ipText(ip) + ":" + std::to_string(port); }

// Adresse IPv4 (ordre réseau) d'un nom ou d'une adresse écrite ("192.168.1.20", "localhost"...).
bool resolve(const std::string& host, uint32_t& ip) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || !result) return false;
    ip = reinterpret_cast<const sockaddr_in*>(result->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(result);
    return true;
}

bool isLoopback(uint32_t ip) { return (ntohl(ip) >> 24) == 127; }
#else
std::string addressText(uint32_t, uint16_t) { return "?"; }
#endif
}  // namespace

NetSession::NetSession(NetplayRequest request, std::string gameCode, std::string playerName)
    : request_(std::move(request)), gameCode_(std::move(gameCode)), name_(std::move(playerName)) {
    port_ = request_.port ? request_.port : kNetplayDefaultPort;
    if (name_.size() > kMaxNameBytes) name_.resize(kMaxNameBytes);
    gameCode_.resize(4, ' ');
    if (const char* latency = SDL_getenv("DSL_LATENCE_MS")) {
        latencyMs_ = (uint32_t)SDL_atoi(latency);
        if (latencyMs_) SDL_Log("[réseau] TEST : délai simulé de %u ms à chaque envoi", latencyMs_);
    }
}

#ifdef _WIN32

NetSession::~NetSession() {
    if (peer_) sendToPeer(Bye);  // prévient l'autre joueur tout de suite (sinon : 6 s d'attente)
    stopReceiver_ = true;  // le fil de réception se réveille au plus tard 20 ms après
    if (receiver_.joinable()) receiver_.join();
    if (socket_ != INVALID_SOCKET) closesocket(socket_);
    if (wsaStarted_) WSACleanup();
    // Pas d'appel au cœur ici : il arrête lui-même sa session en déchargeant le jeu.
}

bool NetSession::open(std::string& error) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        error = "le réseau de Windows est indisponible.";
        return false;
    }
    wsaStarted_ = true;

    socket_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_ == INVALID_SOCKET) {
        error = "impossible d'ouvrir une connexion réseau.";
        SDL_Log("[réseau] socket : erreur %d", WSAGetLastError());
        return false;
    }
    u_long nonBlocking = 1;
    ioctlsocket(socket_, FIONBIO, &nonBlocking);  // on lit sans jamais attendre
    // Windows signale « port fermé en face » comme une erreur de lecture du socket : sans
    // ceci, l'invité qui frappe avant que l'hôte soit prêt verrait sa connexion « coupée ».
    BOOL reportReset = FALSE;
    DWORD bytes = 0;
    WSAIoctl(socket_, SIO_UDP_CONNRESET, &reportReset, sizeof(reportReset), nullptr, 0, &bytes, nullptr, nullptr);
    int bufferSize = 1 << 20;
    setsockopt(socket_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&bufferSize), sizeof(bufferSize));
    setsockopt(socket_, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&bufferSize), sizeof(bufferSize));

    sockaddr_in local{};
    local.sin_family = AF_INET;
    if (request_.isHost()) {
        // Hôte : on écoute sur le port de la partie (toutes les adresses, sauf si précisé)
        uint32_t ip = htonl(INADDR_ANY);
        if (!request_.address.empty() && !resolve(request_.address, ip)) {
            error = "adresse d'écoute inconnue : " + request_.address + ".";
            return false;
        }
        local.sin_addr.s_addr = ip;
        local.sin_port = htons(port_);
    } else {
        if (request_.address.empty() || !resolve(request_.address, hostIp_)) {
            error = "adresse de l'hôte introuvable : " + request_.address + ".";
            return false;
        }
        // Invité : n'importe quel port libre. Vers une adresse locale (deux launchers sur le
        // même PC), on reste sur 127.0.0.1 : Windows ne demande alors rien au pare-feu.
        local.sin_addr.s_addr = isLoopback(hostIp_) ? htonl(INADDR_LOOPBACK) : htonl(INADDR_ANY);
        local.sin_port = 0;
    }
    if (bind(socket_, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        const int err = WSAGetLastError();
        SDL_Log("[réseau] bind : erreur %d", err);
        error = err == WSAEADDRINUSE ? "le port " + std::to_string(port_) +
                                           " est déjà utilisé (une autre partie est-elle déjà ouverte ?)."
                                     : "impossible d'ouvrir le port " + std::to_string(port_) + ".";
        return false;
    }
    if (request_.isHost())
        SDL_Log("[réseau] hôte : en écoute sur %s (pseudo : %s, jeu : %s)",
                addressText(local.sin_addr.s_addr, port_).c_str(), name_.c_str(), gameCode_.c_str());
    else
        SDL_Log("[réseau] invité : connexion à %s (pseudo : %s, jeu : %s)", addressText(hostIp_, port_).c_str(),
                name_.c_str(), gameCode_.c_str());
    receiver_ = std::thread([this] { receiveLoop(); });
    return true;
}

void NetSession::sendRaw(uint8_t type, const void* payload, size_t size, uint32_t ip, uint16_t port) {
    if (socket_ == INVALID_SOCKET) return;
    if (kHeaderSize + size > kMaxDatagram) {
        if (!tooBigLogged_) SDL_Log("[réseau] paquet trop gros ignoré (%zu octets)", size);
        tooBigLogged_ = true;
        return;
    }
    out_.resize(kHeaderSize + size);
    std::memcpy(out_.data(), kMagic, 4);
    out_[4] = kProtocolVersion;
    out_[5] = type;
    if (size) std::memcpy(out_.data() + kHeaderSize, payload, size);
    lastSentMs_ = SDL_GetTicks();
    if (latencyMs_) {  // tests : envoyé plus tard par flushDelayed()
        std::lock_guard<std::mutex> lock(delayedMutex_);
        delayed_.push_back({lastSentMs_ + latencyMs_, out_, ip, port});
        return;
    }
    sendNow(out_, ip, port);
}

void NetSession::sendNow(const std::vector<uint8_t>& datagram, uint32_t ip, uint16_t port) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = ip;
    to.sin_port = htons(port);
    sendto(socket_, reinterpret_cast<const char*>(datagram.data()), (int)datagram.size(), 0,
           reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void NetSession::flushDelayed() {
    std::lock_guard<std::mutex> lock(delayedMutex_);
    const uint64_t now = SDL_GetTicks();
    while (!delayed_.empty() && delayed_.front().due <= now) {
        sendNow(delayed_.front().datagram, delayed_.front().ip, delayed_.front().port);
        delayed_.pop_front();
    }
}

// Fil de réception : attend les paquets (select), répond aux Ping sans délai, note l'heure
// d'arrivée des Pong, puis confie tout à receiveAll() (fil principal) par inbox_.
void NetSession::receiveLoop() {
    std::vector<uint8_t> buffer(kMaxDatagram);
    bool errorLogged = false;
    while (!stopReceiver_) {
        bool waiting = false;  // tests : des paquets retenus attendent leur heure
        if (latencyMs_) {
            flushDelayed();
            std::lock_guard<std::mutex> lock(delayedMutex_);
            waiting = !delayed_.empty();
        }
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET((SOCKET)socket_, &readable);
        timeval wait{0, waiting ? 1000 : 20000};  // 1 ms, sinon 20 ms (pour voir stopReceiver_)
        if (select(0, &readable, nullptr, nullptr, &wait) <= 0) continue;
        for (;;) {
            sockaddr_in from{};
            int fromSize = sizeof(from);
            const int n = recvfrom(socket_, reinterpret_cast<char*>(buffer.data()), (int)buffer.size(), 0,
                                   reinterpret_cast<sockaddr*>(&from), &fromSize);
            if (n < 0) {
                const int err = WSAGetLastError();
                if (err == WSAEMSGSIZE || err == WSAECONNRESET) continue;
                if (err != WSAEWOULDBLOCK && !errorLogged) SDL_Log("[réseau] réception : erreur %d", err);
                errorLogged = errorLogged || err != WSAEWOULDBLOCK;
                break;  // plus rien à lire
            }
            const uint64_t nowUs = SDL_GetTicksNS() / 1000;
            int64_t rttUs = -1;
            const bool ours = n >= (int)(kHeaderSize + sizeof(uint32_t)) && std::memcmp(buffer.data(), kMagic, 4) == 0 &&
                              buffer[4] == kProtocolVersion;
            if (ours && buffer[5] == Ping) {
                // Réponse immédiate : même heure, type Pong, renvoyée à l'expéditeur
                std::vector<uint8_t> pong(buffer.begin(), buffer.begin() + kHeaderSize + sizeof(uint32_t));
                pong[5] = Pong;
                if (latencyMs_) {
                    std::lock_guard<std::mutex> lock(delayedMutex_);
                    delayed_.push_back({SDL_GetTicks() + latencyMs_, pong, from.sin_addr.s_addr, ntohs(from.sin_port)});
                } else {
                    sendNow(pong, from.sin_addr.s_addr, ntohs(from.sin_port));
                }
            } else if (ours && buffer[5] == Pong) {
                uint32_t sentAt = 0;
                std::memcpy(&sentAt, buffer.data() + kHeaderSize, sizeof(sentAt));
                rttUs = (int64_t)(uint32_t)((uint32_t)nowUs - sentAt);  // horloge sur 32 bits : différence modulo 2^32
            }
            std::lock_guard<std::mutex> lock(inboxMutex_);
            inbox_.push_back({std::vector<uint8_t>(buffer.begin(), buffer.begin() + n), from.sin_addr.s_addr,
                              ntohs(from.sin_port), rttUs});
        }
    }
}

// Fil principal (chaque image, et pendant retro_run quand le cœur attend un paquet) : traite
// les paquets arrivés depuis la dernière fois.
void NetSession::receiveAll() {
    {
        std::lock_guard<std::mutex> lock(inboxMutex_);
        if (inbox_.empty()) return;
        inboxWork_.swap(inbox_);
    }
    for (const Received& r : inboxWork_) {
        pendingRttUs_ = r.rttUs;
        handle(r.data.data(), r.data.size(), r.ip, r.port);
    }
    pendingRttUs_ = -1;
    inboxWork_.clear();
}

std::vector<LocalAddress> localAddresses() {
    std::vector<LocalAddress> result;
    // Taille inconnue d'avance : on essaie avec 16 Ko, puis avec la taille demandée
    ULONG size = 16 * 1024;
    std::vector<uint8_t> buffer;
    ULONG err = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && err == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        err = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_DNS_SERVER |
                                                GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_ANYCAST,
                                   nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    if (err != NO_ERROR) {
        SDL_Log("[réseau] liste des adresses indisponible (erreur %lu)", err);
        return result;
    }
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
            const uint32_t ip = ntohl(sin->sin_addr.s_addr);
            if ((ip >> 24) == 127 || (ip >> 16) == 0xA9FE) continue;  // 127.x, 169.254.x (pas de réseau)
            const bool tailscale = (ip >> 22) == (100u << 2 | 1u);    // 100.64.0.0/10
            // Les cartes virtuelles (WSL, Hyper-V, VirtualBox...) n'ont pas de passerelle : on
            // les ignore, sauf Tailscale qui n'en a pas non plus.
            if (!tailscale && !a->FirstGatewayAddress) continue;
            const bool lan = (ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8;
            result.push_back({ipText(sin->sin_addr.s_addr), tailscale ? "Tailscale" : lan ? "réseau local" : "Internet"});
        }
    }
    return result;
}

#else  // pas Windows : multijoueur indisponible

std::vector<LocalAddress> localAddresses() { return {}; }

NetSession::~NetSession() = default;
bool NetSession::open(std::string& error) {
    error = "le multijoueur n'existe que sous Windows.";
    return false;
}
void NetSession::sendRaw(uint8_t, const void*, size_t, uint32_t, uint16_t) {}
void NetSession::sendNow(const std::vector<uint8_t>&, uint32_t, uint16_t) {}
void NetSession::flushDelayed() {}
void NetSession::receiveAll() {}

#endif

void NetSession::sendToPeer(uint8_t type, const void* payload, size_t size) {
    if (peer_) sendRaw(type, payload, size, peerIp_, peerPort_);
}

void NetSession::send(const void* data, size_t size, uint16_t to) {
    // Rien à transporter (le cœur demande seulement d'« envoyer ce qui attend ») : nous
    // envoyons toujours tout de suite.
    if (!data || size == 0 || !peer_) return;
    // Deux joueurs : un paquet est soit pour tout le monde, soit pour l'autre.
    const uint16_t other = request_.isHost() ? 1 : 0;
    if (to != 0xFFFF && to != other) return;
    sendToPeer(Data, data, size);
}

void NetSession::update() {
    // Hôte : la session existe dès le chargement du jeu, même seul (identifiant 0)
    if (request_.isHost() && !coreStarted_) {
        coreStarted_ = true;
        if (core.start) core.start(0);
    }
    receiveAll();
    // L'heure est lue après la réception : elle a pu noter une arrivée « plus tard » que
    // maintenant, et la différence (non signée) deviendrait énorme.
    const uint64_t now = SDL_GetTicks();

    if (!request_.isHost() && !peer_ && !refused_ && now - lastHelloMs_ >= kHelloEveryMs) {
        // Invité pas encore accepté : on (re)frappe à la porte
        std::string hello = gameCode_ + name_;
        sendRaw(Hello, hello.data(), hello.size(), hostIp_, port_);
        lastHelloMs_ = now;
    }
    if (peer_ && now - lastPingMs_ >= kPingEveryMs) {  // présence + mesure du délai (réponse : Pong)
        const uint32_t sentAt = (uint32_t)(SDL_GetTicksNS() / 1000);  // microsecondes (modulo 2^32)
        sendToPeer(Ping, &sentAt, sizeof(sentAt));
        lastPingMs_ = now;
    }
    if (peer_ && now - lastReceivedMs_ > kTimeoutMs) peerLost("Plus de nouvelles de l'autre joueur : connexion perdue");
}

void NetSession::handle(const uint8_t* data, size_t size, uint32_t ip, uint16_t port) {
    if (size < kHeaderSize || std::memcmp(data, kMagic, 4) != 0) return;  // pas pour nous
    if (data[4] != kProtocolVersion) {
        if (!badVersionLogged_) status("L'autre joueur a une autre version du launcher");
        badVersionLogged_ = true;
        return;
    }
    if (request_.isHost()) handleAsHost(data[5], data + kHeaderSize, size - kHeaderSize, ip, port);
    else if (ip == hostIp_ && port == port_) handleAsGuest(data[5], data + kHeaderSize, size - kHeaderSize);
}

void NetSession::handleAsHost(uint8_t type, const uint8_t* payload, size_t size, uint32_t ip, uint16_t port) {
    const bool fromPeer = peer_ && ip == peerIp_ && port == peerPort_;
    if (type == Hello) {
        auto refuse = [&](Reason why, const char* log) {
            sendRaw(Refuse, &why, 1, ip, port);
            SDL_Log("[réseau] %s refusé : %s", addressText(ip, port).c_str(), log);
        };
        if (peer_ && !fromPeer) return refuse(Full, "la partie a déjà deux joueurs");
        if (size < 4) return;
        const std::string code(reinterpret_cast<const char*>(payload), 4);
        const std::string name(reinterpret_cast<const char*>(payload) + 4, size - 4);
        if (code != gameCode_) return refuse(OtherGame, ("jeu différent (" + code + ")").c_str());
        if (name == name_) return refuse(SameName, "même pseudo que l'hôte");
        if (!peer_) {
            if (core.connected) core.connected(1);
            peer_ = true;
            peerIp_ = ip;
            peerPort_ = port;
            peerName_ = name;
            lastReceivedMs_ = SDL_GetTicks();
            status(name + " a rejoint la partie");
        }
        sendToPeer(Welcome, name_.data(), name_.size());  // aussi pour un « Bonjour » répété
        return;
    }
    if (!fromPeer) return;
    lastReceivedMs_ = SDL_GetTicks();
    if (handleDelay(type, payload, size)) return;
    if (type == Data && core.receive) core.receive(payload, size, 1);
    else if (type == Bye) peerLost(peerName_ + " a quitté la partie");
}

void NetSession::handleAsGuest(uint8_t type, const uint8_t* payload, size_t size) {
    switch (type) {
    case Welcome:
        if (peer_) break;
        peer_ = true;
        peerIp_ = hostIp_;
        peerPort_ = port_;
        peerName_.assign(reinterpret_cast<const char*>(payload), size);
        lastReceivedMs_ = SDL_GetTicks();
        status("Connecté à la partie de " + peerName_);
        coreStarted_ = true;
        if (core.start) core.start(1);
        break;
    case Refuse: {
        if (refused_ || size < 1) break;
        refused_ = true;
        const uint8_t why = payload[0];
        status(why == OtherGame  ? "L'hôte joue à un autre jeu (ou une autre version du jeu)"
               : why == SameName ? "L'hôte a le même pseudo que toi : changes-en dans les réglages"
                                 : "La partie a déjà deux joueurs");
        break;
    }
    case Data:
        lastReceivedMs_ = SDL_GetTicks();
        if (peer_ && core.receive) core.receive(payload, size, 0);
        break;
    case Ping:
    case Pong:
        lastReceivedMs_ = SDL_GetTicks();
        if (peer_) handleDelay(type, payload, size);
        break;
    case Bye:
        if (peer_) peerLost("L'hôte a fermé la partie");
        break;
    default:
        break;
    }
}

// Ping et Pong : le fil de réception a déjà répondu au Ping et mesuré le délai du Pong
// (pendingRttUs_) ; ici on garde les dernières mesures. Renvoie true si c'était l'un des deux.
bool NetSession::handleDelay(uint8_t type, const uint8_t* /*payload*/, size_t /*size*/) {
    if (type != Ping && type != Pong) return false;
    if (type == Ping || pendingRttUs_ < 0) return true;  // simple signe de vie
    const uint32_t rttUs = (uint32_t)pendingRttUs_;
    if (rttUs > 10'000'000) return true;  // réponse à un Ping d'avant une reconnexion : ignorée
    // On garde les 5 dernières mesures et on affiche la plus petite : un paquet peut attendre
    // un peu chez Windows ou dans la box, le minimum donne le délai propre du réseau.
    delaySamples_.push_back(rttUs);
    if (delaySamples_.size() > 5) delaySamples_.pop_front();
    uint32_t best = rttUs;
    for (uint32_t s : delaySamples_) best = s < best ? s : best;
    delayMs_ = (int)((best + 500) / 1000);  // arrondi à la milliseconde
    if (++delayCount_ % 15 == 1)
        SDL_Log("[réseau] délai avec %s : %d ms (dernière mesure %.1f ms)", peerName_.c_str(), delayMs_,
                rttUs / 1000.0);
    return true;
}

// L'autre joueur est parti (ou ne répond plus).
//   Hôte : on attend un nouveau joueur. Invité : on arrête la session et on refrappe à la porte.
void NetSession::peerLost(const std::string& why) {
    if (!peer_) return;
    peer_ = false;
    delaySamples_.clear();
    delayMs_ = -1;
    delayCount_ = 0;
    status(why);
    if (request_.isHost()) {
        if (core.disconnected) core.disconnected(1);
    } else {
        coreStarted_ = false;
        lastHelloMs_ = 0;
        if (core.stop) core.stop();
    }
}

void NetSession::status(const std::string& message) {
    SDL_Log("[réseau] %s", message.c_str());
    if (onStatus) onStatus(message);
}

std::string NetSession::stateText() const {
    if (peer_) return request_.isHost() ? "Partie à deux : " + peerName_ + " est connecté"
                                        : "Partie à deux : connecté à " + peerName_;
    if (request_.isHost()) {
        // L'adresse à donner à l'autre joueur (la première trouvée ; toutes sont dans le panneau)
        std::string text = "Partie à deux : en attente d'un joueur";
        const auto addresses = localAddresses();
        if (!addresses.empty()) text += ". Ton adresse : " + addresses.front().ip;
        if (port_ != kNetplayDefaultPort) text += " (port " + std::to_string(port_) + ")";
        return text;
    }
    return "Partie à deux : connexion à " + request_.address + "…";
}
