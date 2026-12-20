#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>

// Partie à deux demandée au lancement d'un jeu (voir net/NetSession.h).
//   Hôte   : ouvre la partie et attend l'autre joueur sur un port.
//   Invité : se connecte à l'adresse de l'hôte.
struct NetplayRequest {
    enum class Mode { None, Host, Join };
    Mode mode = Mode::None;
    std::string address;  // invité : adresse de l'hôte ; hôte : adresse d'écoute (vide = toutes)
    uint16_t port = 0;    // 0 = port par défaut

    bool active() const { return mode != Mode::None; }
    bool isHost() const { return mode == Mode::Host; }
};

// Port UDP utilisé si on n'en précise pas (à ouvrir sur la box de l'hôte pour jouer par Internet).
inline constexpr uint16_t kNetplayDefaultPort = 55440;

// "adresse:port", "adresse", ":port" ou "" -> adresse et port (0 = port par défaut).
// Les espaces autour sont ignorés (adresse collée depuis un message). false : port invalide.
inline bool parseNetplayAddress(std::string text, NetplayRequest& out) {
    const auto first = text.find_first_not_of(" \t\r\n");
    const auto last = text.find_last_not_of(" \t\r\n");
    text = first == std::string::npos ? "" : text.substr(first, last - first + 1);
    const auto colon = text.rfind(':');
    out.address = text.substr(0, colon);
    out.port = 0;
    if (colon == std::string::npos) return true;
    char* end = nullptr;
    const long port = std::strtol(text.c_str() + colon + 1, &end, 10);
    if (port <= 0 || port > 65535 || (end && *end)) return false;
    out.port = (uint16_t)port;
    return true;
}
