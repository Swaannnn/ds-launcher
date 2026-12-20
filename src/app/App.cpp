#include "app/App.h"

#include <RmlUi/Core.h>
#include <RmlUi_Platform_SDL.h>
#include <RmlUi_Renderer_SDL.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "app/DiscordPresence.h"
#include "app/UiSounds.h"
#include "app/Utf8Path.h"
#include "app/Version.h"
#include "library/Library.h"
#include "ui/GameScene.h"
#include "ui/LibraryScene.h"

namespace {

// Interface système RmlUi : celle du backend SDL, plus les messages de RmlUi
// (image introuvable, erreur dans un .rml ou .rcss...) envoyés dans la console.
// Par défaut, RmlUi les envoie au débogueur Windows : invisibles dans la console.
class RmlSystemInterface : public SystemInterface_SDL {
public:
    using SystemInterface_SDL::SystemInterface_SDL;

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        if (type == Rml::Log::LT_DEBUG) return true;
        const char* level = (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT) ? "erreur"
                            : type == Rml::Log::LT_WARNING                               ? "attention"
                                                                                         : "info";
        SDL_Log("[rmlui][%s] %s", level, message.c_str());
        return true;  // true : continuer (false arrêterait le programme sur une assertion)
    }
};

}  // namespace

App::App(const std::string& basePath)
    : paths_(Paths::fromBase(basePath)),
      config_(Config::loadOrCreate(paths_)),
      discord_(std::make_unique<DiscordPresence>(kDiscordAppId)) {}

App::~App() {
    // Ordre important : scènes (et donc cœur libretro) -> RmlUi -> SDL
    if (current_) current_->onExit();
    current_ = nullptr;
    gameScene_.reset();
    libraryScene_.reset();
    discord_.reset();  // retire le statut et arrête son fil
    if (rmlInitialised_) Rml::Shutdown();
    rmlRender_.reset();
    rmlSystem_.reset();
    sounds_.reset();  // flux audio : avant SDL_Quit
    for (SDL_Gamepad* p : pads_) SDL_CloseGamepad(p);
    pads_.clear();
    pad_ = nullptr;
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

bool App::init() {
    SDL_SetAppMetadata("DS Launcher", kAppVersion, "ds-launcher");
    // Icône de la fenêtre et de la barre des tâches : celle de l'exe (ressource n° 1, ds-launcher.rc)
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init : %s", SDL_GetError());
        return false;
    }

    // Taille « normale » : jamais plus grande que l'espace utilisable de l'écran
    // (sinon la barre de titre et les bords, ajoutés par Windows, dépassent).
    int width = config_.windowWidth, height = config_.windowHeight;
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
        width = SDL_clamp(width, 640, usable.w * 9 / 10);
        height = SDL_clamp(height, 480, usable.h * 85 / 100);
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (config_.maximized) flags |= SDL_WINDOW_MAXIMIZED;  // occupe tout l'écran, sans dépasser
    if (config_.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
    window_ = SDL_CreateWindow("DS Launcher", width, height, flags);
    if (!window_) { SDL_Log("Fenêtre : %s", SDL_GetError()); return false; }
    SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);  // pour la taille normale
    logWindowState("création");
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) { SDL_Log("Rendu : %s", SDL_GetError()); return false; }
    SDL_SetRenderVSync(renderer_, 0);  // la cadence est gérée par l'App (le jeu impose ~59,83 fps)

    // --- RmlUi
    rmlSystem_ = std::make_unique<RmlSystemInterface>(window_);
    rmlRender_ = std::make_unique<RenderInterface_SDL>(renderer_);
    Rml::SetSystemInterface(rmlSystem_.get());
    Rml::SetRenderInterface(rmlRender_.get());
    if (!Rml::Initialise()) { SDL_Log("RmlUi : échec d'initialisation"); return false; }
    rmlInitialised_ = true;
    loadFonts();

    int w = 0, h = 0;
    SDL_GetCurrentRenderOutputSize(renderer_, &w, &h);
    ui_ = Rml::CreateContext("main", Rml::Vector2i(w, h));
    if (!ui_) { SDL_Log("RmlUi : contexte non créé"); return false; }
    ui_->SetDensityIndependentPixelRatio(SDL_GetWindowDisplayScale(window_));

    openAllGamepads();

    // --- Sons de l'interface (sans son, le launcher fonctionne quand même)
    sounds_ = std::make_unique<UiSounds>();
    sounds_->open(paths_.assets + "sounds/");
    sounds_->setEnabled(config_.uiSounds);

    // --- Bibliothèque
    library_ = std::make_unique<Library>(paths_);
    library_->scan(config_.romDirectory);

    libraryScene_ = std::make_unique<LibraryScene>(*this);
    if (!libraryScene_->load()) return false;
    current_ = libraryScene_.get();
    current_->onEnter();

    // Sans le cœur, aucun jeu ne peut démarrer : on le dit tout de suite
    std::error_code ec;
    if (!std::filesystem::is_regular_file(toPath(config_.corePath), ec)) {
        SDL_Log("[core] introuvable : %s", config_.corePath.c_str());
        libraryScene_->showMessage("L'émulateur melonDS DS est introuvable (" + config_.corePath +
                                       ") : les jeux ne pourront pas démarrer.",
                                   12.0f, true);
    }
    return true;
}

void App::loadFonts() {
    // Police "ui" utilisée par les feuilles de style. Ordre de recherche :
    // assets/fonts/ (si tu y mets ta propre police), puis Segoe UI (Windows), puis DejaVu (Linux).
    struct Candidate { std::string regular, bold; };
    const char* winDir = SDL_getenv("WINDIR");
    std::string winFonts = std::string(winDir ? winDir : "C:/Windows") + "/Fonts/";
    const Candidate candidates[] = {
        {paths_.assets + "fonts/ui-regular.ttf", paths_.assets + "fonts/ui-bold.ttf"},
        {winFonts + "segoeui.ttf", winFonts + "segoeuib.ttf"},
        {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"},
    };
    std::error_code ec;
    for (const auto& c : candidates) {
        if (!std::filesystem::exists(toPath(c.regular), ec)) continue;
        Rml::LoadFontFace(c.regular, "ui", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Normal);
        if (std::filesystem::exists(toPath(c.bold), ec))
            Rml::LoadFontFace(c.bold, "ui", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Bold);
        SDL_Log("[ui] police : %s", c.regular.c_str());
        // Police de secours pour les symboles absents de la police principale (étoile des favoris...)
        const std::string symbols = winFonts + "seguisym.ttf";
        if (std::filesystem::exists(toPath(symbols), ec)) Rml::LoadFontFace(symbols, true);
        return;
    }
    SDL_Log("[ui] aucune police trouvée : place un fichier assets/fonts/ui-regular.ttf");
}

void App::openAllGamepads() {
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) addGamepad(ids[i]);
    SDL_free(ids);
    if (count == 0) SDL_Log("[manette] aucune manette détectée (clavier : flèches, Entrée, Échap)");
}

// Ouvre une manette. SDL envoie aussi GAMEPAD_ADDED pour celles déjà branchées
// au démarrage : on vérifie qu'elle n'est pas déjà ouverte.
void App::addGamepad(SDL_JoystickID id) {
    if (SDL_GetGamepadFromID(id)) return;
    SDL_Gamepad* p = SDL_OpenGamepad(id);
    if (!p) {
        SDL_Log("[manette] impossible d'ouvrir la manette %u : %s", (unsigned)id, SDL_GetError());
        return;
    }
    pads_.push_back(p);
    SDL_Log("[manette] connectée : %s (type %s)", SDL_GetGamepadName(p),
            SDL_GetGamepadStringForType(SDL_GetGamepadType(p)));
    if (!pad_) pad_ = p;
}

void App::removeGamepad(SDL_JoystickID id) {
    bool wasActive = false;
    for (auto it = pads_.begin(); it != pads_.end(); ++it) {
        if (SDL_GetGamepadID(*it) != id) continue;
        SDL_Log("[manette] déconnectée : %s", SDL_GetGamepadName(*it));
        if (*it == pad_) {
            pad_ = nullptr;
            wasActive = true;
        }
        SDL_CloseGamepad(*it);
        pads_.erase(it);
        break;
    }
    if (!pad_ && !pads_.empty()) pad_ = pads_.front();  // on se rabat sur une autre manette
    // Celle avec laquelle on jouait a disparu (pile vide, câble...) : la scène réagit
    if (wasActive && current_) current_->onGamepadLost();
}

// La manette qui vient de servir devient la manette active (utile avec plusieurs
// manettes, ou quand un logiciel comme Steam crée une manette virtuelle en plus).
void App::setActiveGamepad(SDL_JoystickID id) {
    SDL_Gamepad* p = SDL_GetGamepadFromID(id);
    if (!p || p == pad_) return;
    pad_ = p;
    SDL_Log("[manette] manette active : %s", SDL_GetGamepadName(p));
}

bool App::isFullscreen() const { return (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0; }

// Plein écran « bureau » (sans changer la résolution de l'écran). En le quittant,
// Windows rend à la fenêtre son état d'avant (agrandie ou taille normale).
void App::setFullscreen(bool on) {
    if (on == isFullscreen()) return;
    if (!SDL_SetWindowFullscreen(window_, on)) SDL_Log("[fenêtre] plein écran : %s", SDL_GetError());
    SDL_SyncWindow(window_);  // attendre que le changement soit appliqué
    logWindowState(on ? "plein écran" : "fenêtré");
}

// F11. Dans la bibliothèque, le choix est mémorisé ; en jeu, il ne vaut que pour cette partie.
void App::toggleFullscreen() {
    setFullscreen(!isFullscreen());
    if (current_ == gameScene_.get()) return;
    config_.fullscreen = isFullscreen();
    config_.save(paths_);
}

void App::setLibraryFullscreen(bool on) {
    config_.fullscreen = on;
    config_.save(paths_);
    if (current_ != gameScene_.get()) setFullscreen(on);
}

void App::logWindowState(const char* when) {
    int w = 0, h = 0;
    SDL_GetWindowSize(window_, &w, &h);
    const SDL_WindowFlags f = SDL_GetWindowFlags(window_);
    SDL_Log("[fenêtre] %s : %d x %d%s%s", when, w, h, (f & SDL_WINDOW_FULLSCREEN) ? ", plein écran" : "",
            (f & SDL_WINDOW_MAXIMIZED) ? ", agrandie" : "");
}

void App::showLibrary(const std::string& message) {
    pending_ = Pending::Library;
    pendingMessage_ = message;
}

void App::startGame(const std::string& romPath, const NetplayRequest& netplay) {
    pending_ = Pending::Game;
    pendingRom_ = romPath;
    pendingNetplay_ = netplay;
}

void App::applyPendingScene() {
    Pending p = pending_;
    pending_ = Pending::None;
    if (p == Pending::None) return;

    if (current_) current_->onExit();
    current_ = nullptr;
    gameScene_.reset();  // décharge complètement le cœur précédent

    if (p == Pending::Game) {
        auto game = std::make_unique<GameScene>(*this, pendingRom_, pendingNetplay_);
        pendingNetplay_ = {};
        std::string error;
        if (game->start(error)) {
            if (!gamesWindowed_) setFullscreen(true);  // les jeux occupent tout l'écran
            gameScene_ = std::move(game);
            current_ = gameScene_.get();
            current_->onEnter();
            return;
        }
        pendingMessage_ = "Impossible de lancer le jeu : " + error;
    }
    setFullscreen(config_.fullscreen);  // la bibliothèque reprend son état d'avant le jeu
    current_ = libraryScene_.get();
    current_->onEnter();
    if (!pendingMessage_.empty()) libraryScene_->showMessage(pendingMessage_, 9.0f, true);
    pendingMessage_.clear();
}

void App::handleEvent(SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_QUIT:
        running_ = false;
        return;
    case SDL_EVENT_KEY_DOWN:
        if (e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat) { toggleFullscreen(); return; }
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        addGamepad(e.gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        removeGamepad(e.gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        setActiveGamepad(e.gbutton.which);  // avant la scène : elle lit app.gamepad()
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e.gaxis.value > 16000 || e.gaxis.value < -16000) setActiveGamepad(e.gaxis.which);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        ui_->SetDensityIndependentPixelRatio(SDL_GetWindowDisplayScale(window_));
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        ui_->SetDimensions(Rml::Vector2i(e.window.data1, e.window.data2));
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        // On ne retient que la taille « normale » : ni agrandie, ni plein écran
        if (!(SDL_GetWindowFlags(window_) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
            config_.windowWidth = e.window.data1;
            config_.windowHeight = e.window.data2;
        }
        break;
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        // Agrandie ou non : mémorisé pour le prochain lancement (pas pendant le plein écran)
        if (!isFullscreen()) config_.maximized = (SDL_GetWindowFlags(window_) & SDL_WINDOW_MAXIMIZED) != 0;
        break;
    default:
        break;
    }

    // Pendant le fondu sortant, la scène ne reçoit plus rien (pas de double lancement)
    if (fade_ == Fade::Out) return;
    if (current_ && current_->usesUi()) RmlSDL::InputEventHandler(ui_, window_, e);
    if (current_) current_->handleEvent(e);
}

namespace {
constexpr float kFadeSeconds = 0.2f;  // durée de chaque moitié du fondu
}

void App::updateFade(float dt) {
    // Le pas est borné : la 1re image après un chargement a un dt très long
    const float step = std::min(dt, 0.05f) / kFadeSeconds;
    if (fade_ == Fade::Out) {
        fadeAlpha_ = std::min(1.0f, fadeAlpha_ + step);
    } else if (fade_ == Fade::In) {
        fadeAlpha_ = std::max(0.0f, fadeAlpha_ - step);
        if (fadeAlpha_ <= 0.0f) fade_ = Fade::None;
    }
}

// Voile noir par-dessus tout (jeu et interface). RmlUi a pu laisser une zone de
// découpe et son propre mode de mélange : on les remplace (BeginFrame les remet).
void App::drawFade() {
    if (fadeAlpha_ <= 0.0f) return;
    SDL_SetRenderClipRect(renderer_, nullptr);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, (Uint8)std::lround(fadeAlpha_ * 255.0f));
    SDL_RenderFillRect(renderer_, nullptr);
}

int App::run(const LaunchOptions& options) {
    gamesWindowed_ = options.windowed;
    nameOverride_ = options.playerName;
    if (!options.rom.empty()) startGame(options.rom, options.netplay);

    Uint64 prev = SDL_GetTicksNS();
    Uint64 next = prev;
    while (running_) {
        // Changement de scène demandé : d'abord le fondu vers le noir. Une fois l'écran
        // noir affiché, on change de scène (le chargement d'un jeu bloque un instant :
        // on voit du noir), puis le fondu entrant révèle la nouvelle scène.
        if (pending_ != Pending::None && fade_ != Fade::Out) fade_ = Fade::Out;
        if (fade_ == Fade::Out && fadeAlpha_ >= 1.0f) {
            applyPendingScene();
            fade_ = Fade::In;
            prev = next = SDL_GetTicksNS();  // repartir de maintenant, après le chargement
        }

        SDL_Event e;
        while (SDL_PollEvent(&e)) handleEvent(e);
        if (!running_) break;

        Uint64 now = SDL_GetTicksNS();
        float dt = (float)((now - prev) / 1e9);
        prev = now;

        updateFade(dt);
        current_->update(dt);
        ui_->Update();

        rmlRender_->BeginFrame();  // efface l'écran (noir) et prépare le rendu
        current_->render();        // le jeu, s'il y en a un
        ui_->Render();             // l'interface RmlUi par-dessus
        rmlRender_->EndFrame();
        drawFade();                // voile noir du fondu, par-dessus tout
        SDL_RenderPresent(renderer_);

        // Cadence : on attend l'heure de l'image suivante
        const Uint64 frameNs = (Uint64)(1e9 / current_->targetFps());
        next += frameNs;
        now = SDL_GetTicksNS();
        if (next > now) SDL_DelayPrecise(next - now);
        else if (now - next > 3 * frameNs) next = now;  // trop de retard : on se recale
    }
    config_.save(paths_);
    return 0;
}
