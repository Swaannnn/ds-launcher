#pragma once
#include <RmlUi/Core/EventListener.h>

#include <memory>
#include <string>

#include "app/Scene.h"
#include "core/AudioOutput.h"
#include "core/InputMapper.h"
#include "core/VideoOutput.h"
#include "net/NetplayRequest.h"
#include "ui/NavRepeat.h"

class LibretroCore;
class SaveManager;
class NetSession;
namespace Rml { class ElementDocument; class Element; }

// Le jeu en cours, affiché dans la fenêtre du launcher, avec son menu pause.
//   Au lancement, la sauvegarde du jeu (une seule par jeu) est chargée si elle existe.
//   Menu pause : Échap, Select + Start ou bouton Guide.
//   Raccourcis : F2 sauvegarder, F4 recharger la sauvegarde.
// Boutons des menus : disposition DS (A = bouton de droite = valider, B = bouton du bas = retour).
class GameScene : public Scene, private Rml::EventListener {
public:
    GameScene(App& app, std::string romPath, NetplayRequest netplay = {});
    ~GameScene() override;

    // Charge le cœur et la ROM. En cas d'échec, 'error' explique pourquoi.
    bool start(std::string& error);

    void onEnter() override;
    void onExit() override;
    void handleEvent(const SDL_Event& e) override;
    void update(float dt) override;
    void render() override;
    void onGamepadLost() override;  // manette débranchée : pause automatique
    bool usesUi() const override { return paused_; }  // RmlUi reçoit souris/clavier en pause
    double targetFps() const override;

private:
    // --- Sauvegarde du jeu
    bool saveState();
    bool loadState();

    // --- Son
    void setVolume(int percent);
    void changeVolume(int delta);  // en points de pourcentage, arrondi à la dizaine
    void toggleMute();
    void refreshVolume();          // met à jour la barre et le pourcentage
    void saveVolumeIfChanged();    // écrit settings.json si le volume a bougé

    // --- Disposition des écrans (core/ScreenLayout.h)
    void changeLayout(int step);  // +1 suivante, -1 précédente ; retenue pour ce jeu
    void refreshLayout();         // nom affiché dans le menu pause
    void updateTouchArea();       // zone tactile du curseur au stick

    // --- Menu pause (même ordre que la table des noms dans GameScene.cpp)
    enum class Action { Resume, Save, Volume, Layout, SaveAndQuit };
    bool selectedAction(Action& out) const;
    void openPause();
    void closePause();
    void selectItem(int index);
    void activate(Action action);
    void refreshSaveDate();  // date de la sauvegarde, sous le titre du jeu
    void refreshHints();     // aides du bas, selon la ligne sélectionnée
    void handlePauseEvent(const SDL_Event& e);
    void ProcessEvent(Rml::Event& event) override;  // souris (RmlUi)

    void notify(const std::string& text, float seconds = 2.5f);  // message court au joueur
    void refreshDelay();  // partie à deux : délai avec l'autre joueur, en haut à droite

    // --- Partie à deux (net/NetSession.h)
    bool openNetplay(const std::string& gameCode, std::string& error);

    std::string romPath_;
    std::string title_;  // titre du jeu affiché dans les menus
    std::unique_ptr<LibretroCore> core_;
    std::unique_ptr<SaveManager> saves_;
    NetplayRequest netplay_;               // partie à deux demandée au lancement
    std::unique_ptr<NetSession> net_;      // la session, si partie à deux
    std::string playerName_;               // pseudo donné au cœur (partie à deux)
    int shownDelay_ = -2;          // délai affiché (-1 : aucun ; -2 : rien affiché encore)
    bool delayAnnounced_ = false;  // message « Délai avec ... » déjà montré pour cette connexion

    Rml::ElementDocument* doc_ = nullptr;  // assets/ui/game.rml : menu pause et messages
    Rml::Element* menu_ = nullptr;
    Rml::Element* volumeBar_ = nullptr;
    bool paused_ = false;
    int item_ = 0;  // ligne sélectionnée du menu pause
    NavRepeat nav_;
    float osdTimer_ = 0.0f;

    int volumeBeforeMute_ = 100;  // volume rétabli quand on réactive le son
    bool volumeChanged_ = false;
    bool loadPending_ = false;  // charger la sauvegarde après la 1re image

    std::string layout_;       // disposition des écrans en cours (valeur de l'option du cœur)
    int previewFrames_ = 0;    // images à calculer en pause pour montrer une nouvelle disposition
    std::string touchLayout_;  // disposition et taille d'image de la dernière zone tactile calculée
    int touchFrameW_ = 0, touchFrameH_ = 0;

    VideoOutput video_;
    AudioOutput audio_;
    InputMapper input_;
    Uint64 startedNs_ = 0;
};
