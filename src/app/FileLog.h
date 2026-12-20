#pragma once
#include <SDL3/SDL.h>

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#include "app/Utf8Path.h"

// Journal dans un fichier : chaque message SDL_Log est aussi écrit, avec l'heure, dans
// logs/ds-launcher.log (à côté de l'exe). Indispensable en Release, qui n'a pas de console.
// Rotation à chaque démarrage : le journal précédent devient ds-launcher.1.log, et
// l'avant-dernier ds-launcher.2.log (on garde les 3 derniers lancements).
namespace FileLog {
namespace detail {
struct State {
    std::mutex mutex;  // SDL_Log peut être appelé depuis un autre thread (boîte de dialogue...)
    std::ofstream out;
    size_t written = 0;
    SDL_LogOutputFunction previous = nullptr;  // sortie d'avant (console, débogueur)
    void* previousData = nullptr;
};
inline State& state() {
    static State s;
    return s;
}
constexpr size_t kMaxBytes = 20 * 1024 * 1024;  // garde-fou : au-delà, on n'écrit plus

inline void SDLCALL output(void* /*userdata*/, int category, SDL_LogPriority priority, const char* message) {
    State& s = state();
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.out && s.written < kMaxBytes) {
            SDL_Time now = 0;
            SDL_DateTime t{};
            char stamp[32] = "";
            if (SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &t, true))
                SDL_snprintf(stamp, sizeof(stamp), "%02d:%02d:%02d.%03d ", t.hour, t.minute, t.second,
                             t.nanosecond / 1000000);
            s.out << stamp << message << '\n';
            s.out.flush();  // le journal doit être complet même si le programme plante
            s.written += SDL_strlen(stamp) + SDL_strlen(message) + 1;
        }
    }
    if (s.previous) s.previous(s.previousData, category, priority, message);
}
}  // namespace detail

// Ouvre le journal dans 'dir' (créé si besoin) et redirige SDL_Log vers lui.
inline void start(const std::string& dir) {
    namespace fs = std::filesystem;
    detail::State& s = detail::state();
    std::error_code ec;
    fs::create_directories(toPath(dir), ec);
    const std::string base = dir + "ds-launcher";
    fs::rename(toPath(base + ".1.log"), toPath(base + ".2.log"), ec);  // erreurs ignorées : fichiers absents
    fs::rename(toPath(base + ".log"), toPath(base + ".1.log"), ec);
    s.out.open(toPath(base + ".log"), std::ios::binary);
    SDL_GetLogOutputFunction(&s.previous, &s.previousData);
    SDL_SetLogOutputFunction(detail::output, nullptr);
}

// Rend la sortie d'origine et ferme le fichier (fin du programme).
inline void stop() {
    detail::State& s = detail::state();
    SDL_SetLogOutputFunction(s.previous, s.previousData);
    std::lock_guard<std::mutex> lock(s.mutex);
    s.out.close();
}
}  // namespace FileLog
