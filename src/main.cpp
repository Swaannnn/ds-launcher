// DS Launcher
//   ds-launcher                          -> ouvre la bibliothèque
//   ds-launcher <rom.nds>                -> lance directement ce jeu (pratique pour tester)
// Partie à deux (avec une ROM) :
//   --heberger[=adresse][:port]          -> ouvre la partie (port 55440 par défaut)
//   --rejoindre=adresse[:port]           -> rejoint la partie de l'hôte
//   --nom=Pseudo                         -> pseudo pour cette fois (sinon celui des réglages)
//   --fenetre                            -> le jeu reste en fenêtre (deux launchers sur un PC)

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdlib>

#include "app/App.h"
#include "app/FileLog.h"
#include "app/Version.h"

namespace {
void parseAddress(const std::string& text, NetplayRequest& out) {
    if (!parseNetplayAddress(text, out)) SDL_Log("[réseau] port invalide ignoré : '%s'", text.c_str());
}

// Valeur d'une option "--nom=valeur" (ou nullptr si 'arg' n'est pas cette option).
const char* optionValue(const std::string& arg, const char* name) {
    const std::string prefix = std::string(name) + "=";
    if (arg == name) return "";
    if (arg.rfind(prefix, 0) == 0) return arg.c_str() + prefix.size();
    return nullptr;
}

LaunchOptions parseArguments(int argc, char** argv) {
    LaunchOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (const char* v = optionValue(arg, "--heberger")) {
            o.netplay.mode = NetplayRequest::Mode::Host;
            parseAddress(v, o.netplay);
        } else if (const char* w = optionValue(arg, "--rejoindre")) {
            o.netplay.mode = NetplayRequest::Mode::Join;
            parseAddress(w, o.netplay);
        } else if (const char* n = optionValue(arg, "--nom")) {
            o.playerName = n;
        } else if (arg == "--fenetre") {
            o.windowed = true;
        } else if (arg.rfind("--", 0) == 0) {
            SDL_Log("option inconnue ignorée : %s", arg.c_str());
        } else {
            o.rom = arg;
        }
    }
    if (o.netplay.active() && o.rom.empty()) {
        SDL_Log("[réseau] partie à deux ignorée : aucun jeu indiqué");
        o.netplay = {};
    }
    return o;
}
}  // namespace

int main(int argc, char** argv) {
    const char* basePtr = SDL_GetBasePath();
    std::string base = basePtr ? basePtr : "./";
    for (char& c : base) if (c == '\\') c = '/';

    // Journal dans logs/ds-launcher.log, avant tout le reste (la Release n'a pas de console)
    FileLog::start(base + "logs/");
    SDL_Log("DS Launcher %s : démarrage (%s)", kAppVersion, base.c_str());

    int result = 1;
    {
        App app(base);
        if (app.init()) result = app.run(parseArguments(argc, argv));
    }  // l'App est détruite ici (cœur, interface, SDL) : ses derniers messages sont journalisés
    SDL_Log("DS Launcher : fin (code %d)", result);
    FileLog::stop();
    return result;
}
