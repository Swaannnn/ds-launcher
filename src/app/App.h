#pragma once
#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <vector>

#include "app/Config.h"
#include "net/NetplayRequest.h"

namespace Rml { class Context; }
class SystemInterface_SDL;
class RenderInterface_SDL;
class Scene;
class LibraryScene;
class GameScene;
class Library;
class UiSounds;
class DiscordPresence;

// Ce que la ligne de commande demande (voir main.cpp).
struct LaunchOptions {
    std::string rom;         // jeu à lancer tout de suite (vide : bibliothèque)
    NetplayRequest netplay;  // partie à deux pour ce jeu
    std::string playerName;  // pseudo pour cette fois seulement (sinon celui des réglages)
    bool windowed = false;   // jeux en fenêtre plutôt qu'en plein écran (tests à deux sur un PC)
};

// Possède la fenêtre, le rendu, l'interface RmlUi, la manette et les scènes.
class App {
public:
    explicit App(const std::string& basePath);
    ~App();

    bool init();
    int run(const LaunchOptions& options = {});

    // --- Services utilisés par les scènes
    SDL_Window* window() const { return window_; }
    SDL_Renderer* renderer() const { return renderer_; }
    Rml::Context* ui() const { return ui_; }
    SDL_Gamepad* gamepad() const { return pad_; }  // manette active (la dernière utilisée), ou nullptr
    const Paths& paths() const { return paths_; }
    Config& config() { return config_; }
    Library& library() { return *library_; }
    UiSounds& sounds() { return *sounds_; }  // sons de l'interface
    DiscordPresence& discord() { return *discord_; }  // statut « Joue à ... »

    // --- Changements de scène (appliqués à la fin de l'image en cours)
    void showLibrary(const std::string& message = "");
    void startGame(const std::string& romPath, const NetplayRequest& netplay = {});
    // Pseudo pour les parties à deux : celui de la ligne de commande, sinon celui des réglages
    const std::string& playerName() const { return nameOverride_.empty() ? config_.playerName : nameOverride_; }
    void requestQuit() { running_ = false; }

    // Plein écran de la bibliothèque (réglage enregistré, comme F11 dans la bibliothèque)
    void setLibraryFullscreen(bool on);
    bool isFullscreen() const;

private:
    void handleEvent(SDL_Event& e);
    void applyPendingScene();
    void loadFonts();
    void openAllGamepads();
    void addGamepad(SDL_JoystickID id);
    void removeGamepad(SDL_JoystickID id);
    void setActiveGamepad(SDL_JoystickID id);
    void toggleFullscreen();
    void setFullscreen(bool on);
    void logWindowState(const char* when);  // taille et état de la fenêtre, dans la console

    Paths paths_;
    Config config_;
    std::unique_ptr<Library> library_;
    std::unique_ptr<UiSounds> sounds_;
    std::unique_ptr<DiscordPresence> discord_;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::vector<SDL_Gamepad*> pads_;  // toutes les manettes ouvertes
    SDL_Gamepad* pad_ = nullptr;      // manette active : la dernière qui a servi

    std::unique_ptr<SystemInterface_SDL> rmlSystem_;
    std::unique_ptr<RenderInterface_SDL> rmlRender_;
    Rml::Context* ui_ = nullptr;
    bool rmlInitialised_ = false;

    std::unique_ptr<LibraryScene> libraryScene_;
    std::unique_ptr<GameScene> gameScene_;
    Scene* current_ = nullptr;

    enum class Pending { None, Library, Game } pending_ = Pending::None;
    std::string pendingRom_, pendingMessage_;
    NetplayRequest pendingNetplay_;
    bool running_ = true;
    bool gamesWindowed_ = false;  // --fenetre
    std::string nameOverride_;    // --nom=

    // --- Fondu au noir entre deux scènes : sortant (vers le noir), changement de scène
    // pendant que l'écran est noir (chargement du jeu, plein écran), puis entrant.
    enum class Fade { None, Out, In } fade_ = Fade::None;
    float fadeAlpha_ = 0.0f;  // 0 = rien, 1 = écran noir
    void updateFade(float dt);
    void drawFade();
};
