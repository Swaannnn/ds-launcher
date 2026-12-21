#include "net/PublicAddress.h"

#include <SDL3/SDL.h>

#include <mutex>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#endif

namespace {
// État partagé avec le fil de la demande. Jamais détruit : le fil, détaché, peut encore
// s'en servir pendant la fermeture du programme.
struct Shared {
    std::mutex mutex;
    PublicAddressStatus status;
};
Shared& shared() {
    static Shared* s = new Shared;
    return *s;
}

#ifdef _WIN32
// Requête HTTPS GET https://api.ipify.org/ : la réponse est l'adresse, en texte brut.
std::string fetchPublicAddress() {
    std::string body;
    HINTERNET session = WinHttpOpen(L"DS-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return "";
    WinHttpSetTimeouts(session, 3000, 3000, 3000, 3000);  // résolution, connexion, envoi, réception
    HINTERNET connection = WinHttpConnect(session, L"api.ipify.org", INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", L"/", nullptr, WINHTTP_NO_REFERER,
                                                        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                   : nullptr;
    if (request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        DWORD code = 0, size = sizeof(code);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &code, &size, WINHTTP_NO_HEADER_INDEX);
        char buffer[128];
        DWORD read = 0;
        while (code == 200 && body.size() < 64 && WinHttpReadData(request, buffer, sizeof(buffer), &read) && read > 0)
            body.append(buffer, read);
        if (code != 200) SDL_Log("[réseau] adresse Internet : le service a répondu %lu", (unsigned long)code);
    }
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);

    // On ne garde la réponse que si c'est bien une adresse IPv4
    while (!body.empty() && (body.back() == '\n' || body.back() == '\r' || body.back() == ' ')) body.pop_back();
    in_addr parsed{};
    if (body.size() > 15 || inet_pton(AF_INET, body.c_str(), &parsed) != 1) return "";
    return body;
}
#else
std::string fetchPublicAddress() { return ""; }
#endif
}  // namespace

void requestPublicAddress() {
    Shared& s = shared();
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.status.pending) return;
        s.status.pending = true;
    }
    std::thread([&s] {
        const std::string ip = fetchPublicAddress();
        if (ip.empty()) SDL_Log("[réseau] adresse Internet introuvable (pas d'accès à api.ipify.org)");
        else SDL_Log("[réseau] adresse Internet de ce PC : %s", ip.c_str());
        std::lock_guard<std::mutex> lock(s.mutex);
        s.status.pending = false;
        s.status.failed = ip.empty();
        if (!ip.empty()) s.status.ip = ip;
    }).detach();
}

PublicAddressStatus publicAddress() {
    Shared& s = shared();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.status;
}
