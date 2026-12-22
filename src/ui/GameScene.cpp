#include "ui/GameScene.h"

#include <RmlUi/Core.h>

#include <filesystem>
#include <vector>

#include "app/App.h"
#include "app/DiscordPresence.h"
#include "app/UiSounds.h"
#include "app/Utf8Path.h"
#include "core/LibretroCore.h"
#include "core/SaveManager.h"
#include "core/ScreenLayout.h"
#include "library/Library.h"
#include "library/NdsRom.h"
#include "net/NetSession.h"
#include "ui/UiText.h"

namespace {
// Actions du menu pause : attribut data-action des lignes de game.rml,
// dans le même ordre que l'énumération GameScene::Action.
const char* const kActionNames[] = {"resume", "save", "volume", "layout", "savequit"};

bool actionOf(Rml::Element* el, int& out) {
    if (!el) return false;
    const Rml::String a = el->GetAttribute<Rml::String>("data-action", "");
    for (int i = 0; i < (int)SDL_arraysize(kActionNames); ++i)
        if (a == kActionNames[i]) { out = i; return true; }
    SDL_Log("[ui] action de menu inconnue : '%s'", a.c_str());
    return false;
}

// Remonte depuis 'el' jusqu'au premier élément qui porte l'attribut 'attr' (sans dépasser 'stop').
Rml::Element* findWithAttribute(Rml::Element* el, Rml::Element* stop, const char* attr) {
    for (; el && el != stop; el = el->GetParentNode())
        if (el->HasAttribute(attr)) return el;
    return nullptr;
}

constexpr int kVolumeSegments = 10;  // un segment = 10 %
}  // namespace

GameScene::GameScene(App& app, std::string romPath, NetplayRequest netplay)
    : Scene(app), romPath_(std::move(romPath)), netplay_(std::move(netplay)), video_(app.renderer()) {}

GameScene::~GameScene() {
    // L'interface d'abord (elle nous référence comme écouteur d'événements)...
    if (doc_) {
        if (menu_) {
            menu_->RemoveEventListener(Rml::EventId::Click, this);
            menu_->RemoveEventListener(Rml::EventId::Mousemove, this);
        }
        doc_->Close();
    }
    // ...puis la session à deux (elle prévient l'autre joueur), puis le cœur
    // (retro_unload_game écrit les sauvegardes), puis l'audio et la vidéo.
    net_.reset();
    core_.reset();
}

bool GameScene::start(std::string& error) {
    const Paths& p = app_.paths();

    // Vérifications avant de charger quoi que ce soit, pour expliquer clairement un échec
    const std::string fileName = fromPath(toPath(romPath_).filename());
    std::error_code ec;
    if (!std::filesystem::is_regular_file(toPath(romPath_), ec)) {
        error = "fichier introuvable (" + fileName +
                "). Il a peut-être été déplacé : actualise la bibliothèque dans les Réglages.";
        return false;
    }
    const auto info = NdsRom::read(romPath_);  // le code du jeu nomme aussi le dossier de la sauvegarde
    if (!info) {
        error = fileName + " n'est pas une ROM DS lisible (fichier abîmé ?).";
        return false;
    }
    const std::string& corePath = app_.config().corePath;
    if (!std::filesystem::is_regular_file(toPath(corePath), ec)) {
        error = "l'émulateur melonDS DS est absent (" + corePath + ").";
        return false;
    }

    core_ = std::make_unique<LibretroCore>(p.system, p.saves);
    // Le launcher dessine son propre curseur de stylet (InputMapper) : celui du cœur, dessiné
    // dans l'image, ferait doublon. Et le stylet arrive toujours en pointeur, jamais en stick.
    // (Clés et valeurs lues dans les logs [option] ; vérifiées au chargement du cœur.)
    core_->setOption("melonds_show_cursor", "disabled");
    core_->setOption("melonds_touch_mode", "touch");

    // Disposition des écrans : celle choisie pour ce jeu, sinon celle des réglages.
    // Une seule disposition chez le cœur : c'est le launcher qui la change (menu pause).
    const GameEntry* entry = app_.library().find(romPath_);
    const bool ownLayout = entry && !entry->screenLayout.empty();
    layout_ = validScreenLayout(ownLayout ? entry->screenLayout : app_.config().screenLayout);
    core_->setOption("melonds_screen_layout1", layout_);
    core_->setOption("melonds_number_of_screen_layouts", "1");
    core_->setOption("melonds_hybrid_small_screen", "one");  // grand écran + l'autre en petit, sans doublon
    SDL_Log("[écrans] disposition : %s (%s)", layout_.c_str(), ownLayout ? "choisie pour ce jeu" : "réglages");

    // Partie à deux : chaque console doit avoir sa propre adresse MAC, sinon elles ne se
    // voient pas. Sans fichier firmware, melonDS DS donne la même à tout le monde : on lui
    // demande de la calculer à partir du pseudo (différent pour chaque joueur).
    if (netplay_.active()) {
        playerName_ = app_.playerName();
        if (playerName_.empty()) playerName_ = netplay_.isHost() ? "Joueur 1" : "Joueur 2";
        core_->setUsername(playerName_);
        core_->setOption("melonds_mac_address_mode", "from-username");
        core_->cb.netSend = [this](const void* data, size_t size, uint16_t to) {
            if (net_) net_->send(data, size, to);
        };
        core_->cb.netPoll = [this] { if (net_) net_->receiveAll(); };
    }

    core_->cb.video = [this](const void* data, unsigned w, unsigned h, size_t pitch) {
        video_.setRotation(core_->rotation());  // la rotation arrive avec la disposition
        video_.upload(data, w, h, pitch, core_->pixelFormat());
    };
    core_->cb.audio = [this](const int16_t* data, size_t frames) { audio_.push(data, frames); };
    core_->cb.inputPoll = [] {};  // l'état est mis à jour par la boucle d'événements de l'App
    core_->cb.inputState = [this](unsigned port, unsigned device, unsigned, unsigned id) -> int16_t {
        // Menu ouvert : le jeu ne reçoit rien (en partie à deux, il continue de tourner)
        if (port != 0 || paused_) return 0;
        switch (device & RETRO_DEVICE_MASK) {
        case RETRO_DEVICE_JOYPAD:  return input_.joypad(id) ? 1 : 0;
        case RETRO_DEVICE_POINTER: return input_.pointer(id, video_.frameWidth(), video_.frameHeight());
        default: return 0;
        }
    };

    if (!core_->loadCore(corePath)) {
        error = "l'émulateur melonDS DS n'a pas pu être chargé (fichier abîmé ou incompatible).";
        core_.reset();
        return false;
    }
    if (!core_->loadGame(romPath_)) {
        error = "melonDS DS n'a pas pu démarrer " + fileName + " (ROM abîmée ou non prise en charge).";
        core_.reset();
        return false;
    }
    if (netplay_.active() && !openNetplay(info->gameCode, error)) {
        net_.reset();
        core_.reset();
        return false;
    }
    audio_.setVolume(app_.config().volume / 100.0f);
    audio_.open(core_->avInfo().timing.sample_rate);
    input_.setKeyboard(SDL_GetKeyboardState(nullptr));

    saves_ = std::make_unique<SaveManager>(p.saves, romPath_, info->gameCode);
    saves_->migrateOldSlots();
    SDL_Log("[états] dossier : %s", saves_->directory().c_str());

    // Titre du jeu : celui de la bibliothèque, sinon celui de la ROM, sinon le nom du fichier
    if (entry) title_ = entry->name;
    else title_ = info->displayName(NdsRom::French);
    if (title_.empty()) title_ = fromPath(toPath(romPath_).stem());

    // Interface du jeu. Sans elle, le jeu tourne quand même.
    doc_ = app_.ui()->LoadDocument(p.assets + "ui/game.rml");
    if (!doc_) {
        SDL_Log("[ui] game.rml introuvable : pas de menu pause (Échap = retour à la bibliothèque)");
        return true;
    }
    menu_ = doc_->GetElementById("menu");
    menu_->AddEventListener(Rml::EventId::Click, this);
    menu_->AddEventListener(Rml::EventId::Mousemove, this);  // pas Mouseover (voir SettingsPanel::load)

    // Barre de volume en escalier : chaque segment est plus haut que le précédent
    volumeBar_ = doc_->GetElementById("vol-bar");
    std::string segments;
    for (int i = 1; i <= kVolumeSegments; ++i)
        segments += "<div class=\"seg\" data-level=\"" + std::to_string(i) + "\"><div class=\"fill\" style=\"height: " +
                    std::to_string(6 + 2 * i) + "dp;\"></div></div>";
    volumeBar_->SetInnerRML(segments);

    doc_->GetElementById("p-game")->SetInnerRML(escapeRml(title_));
    return true;
}

// Partie à deux : ouvre la session et la relie au cœur.
bool GameScene::openNetplay(const std::string& gameCode, std::string& error) {
    if (!core_->supportsNetplay()) {
        error = "cette version de melonDS DS ne gère pas les parties à deux.";
        return false;
    }
    net_ = std::make_unique<NetSession>(netplay_, gameCode, playerName_);
    LibretroCore* core = core_.get();
    net_->core.start = [core](uint16_t id) { core->netStart(id); };
    net_->core.receive = [core](const void* data, size_t size, uint16_t from) { core->netReceive(data, size, from); };
    net_->core.stop = [core] { core->netStop(); };
    net_->core.connected = [core](uint16_t id) { core->netConnected(id); };
    net_->core.disconnected = [core](uint16_t id) { core->netDisconnected(id); };
    net_->onStatus = [this](const std::string& message) { notify(message, 4.0f); };
    if (!net_->open(error)) {
        error = "partie à deux impossible : " + error;
        return false;
    }
    return true;
}

void GameScene::onEnter() {
    input_.blockUntilReleased();  // le bouton qui a lancé le jeu ne doit pas arriver au jeu
    SDL_HideCursor();  // en jeu, la souris est représentée par le curseur du stylet
    if (doc_) doc_->Show();
    // On reprend toujours la partie sauvegardée. Elle est chargée après la première image,
    // quand le cœur a fini de démarrer la console.
    loadPending_ = saves_ && saves_->exists();
    startedNs_ = SDL_GetTicksNS();
    if (app_.config().discordStatus) app_.discord().setGame(title_);
    SDL_Log("[jeu] démarré : %s%s", romPath_.c_str(), loadPending_ ? " (avec sa sauvegarde)" : "");
    if (net_) notify(net_->stateText(), 6.0f);
}

void GameScene::onExit() {
    saveVolumeIfChanged();  // « Sauvegarder et quitter » ne passe pas par closePause
    SDL_ShowCursor();
    if (doc_) doc_->Hide();
    audio_.close();
    app_.discord().clear();
    const int64_t seconds = (int64_t)((SDL_GetTicksNS() - startedNs_) / 1'000'000'000ULL);
    app_.library().recordSession(romPath_, seconds);
    SDL_Log("[jeu] session terminée (%lld s)", (long long)seconds);
}

double GameScene::targetFps() const {
    double fps = core_ ? core_->avInfo().timing.fps : 0.0;
    return fps > 1.0 ? fps : 60.0;
}

// ---------------------------------------------------------------------------
// Sauvegarde du jeu (save state)
// ---------------------------------------------------------------------------
bool GameScene::saveState() {
    std::vector<uint8_t> data;
    if (!saves_ || !core_->serialize(data)) {
        notify("Sauvegarde impossible");
        return false;
    }
    auto thumbnail = [this](const std::string& file) { return video_.savePng(file); };
    if (!saves_->write(data, thumbnail)) {
        notify("Écriture de la sauvegarde impossible");
        return false;
    }
    SDL_Log("[états] sauvegarde écrite (%zu Ko)", data.size() / 1024);
    notify("Partie sauvegardée");
    return true;
}

bool GameScene::loadState() {
    if (!saves_ || !saves_->exists()) {
        notify("Aucune sauvegarde pour ce jeu");
        return false;
    }
    std::vector<uint8_t> data;
    if (!saves_->read(data) || !core_->unserialize(data)) {
        notify("Chargement de la sauvegarde impossible");
        return false;
    }
    SDL_Log("[états] sauvegarde chargée");
    notify("Sauvegarde chargée");
    return true;
}

void GameScene::notify(const std::string& text, float seconds) {
    SDL_Log("[jeu] %s", text.c_str());
    if (!doc_) return;
    if (auto* osd = doc_->GetElementById("osd")) {
        osd->SetInnerRML(escapeRml(text));
        osd->SetClass("visible", true);
        osdTimer_ = seconds;
    }
}

// Partie à deux : délai aller-retour avec l'autre joueur (mesuré chaque seconde par
// NetSession), en haut à droite : vert = parfait, orange = le jeu peut ralentir, rouge = trop
// lent. Au premier délai fiable (3 mesures), un message explique ce qu'il donne.
void GameScene::refreshDelay() {
    if (!doc_) return;
    const int ms = net_->connected() ? net_->delayMs() : -1;
    if (ms < 0) delayAnnounced_ = false;  // déconnecté : on réannoncera à la prochaine connexion
    const DelayQuality quality = delayQuality(ms);
    if (ms >= 0 && !delayAnnounced_ && net_->delayMeasures() >= 3) {
        delayAnnounced_ = true;
        const std::string head = "Délai avec " + net_->peerName() + " : " + std::to_string(ms) + " ms";
        notify(quality == DelayQuality::Good   ? head + " : parfait pour jouer à deux"
               : quality == DelayQuality::Slow ? head + " : le jeu risque de ralentir"
                                               : head + " : trop lent, le jeu va beaucoup ralentir (il faut moins de 15 ms)",
               7.0f);
    }
    if (ms == shownDelay_) return;  // rien de neuf : on ne touche pas au document
    shownDelay_ = ms;
    Rml::Element* el = doc_->GetElementById("net-delay");
    if (!el) return;
    el->SetClass("visible", ms >= 0);
    if (ms < 0) return;
    el->SetClass("good", quality == DelayQuality::Good);
    el->SetClass("slow", quality == DelayQuality::Slow);
    el->SetClass("bad", quality == DelayQuality::TooSlow);
    el->SetInnerRML("Délai " + std::to_string(ms) + " ms");
}

// ---------------------------------------------------------------------------
// Menu pause
// ---------------------------------------------------------------------------
void GameScene::openPause() {
    if (!doc_) {  // pas d'interface : comportement d'avant, retour direct
        app_.showLibrary();
        return;
    }
    paused_ = true;
    // Partie à deux : le jeu continue (l'autre console attend nos réponses en permanence ;
    // l'arrêter figerait l'autre joueur). Seules nos commandes sont coupées.
    if (!net_) audio_.pause(true);
    app_.sounds().play(UiSound::Confirm);
    input_.releaseMouse();
    SDL_ShowCursor();  // le menu se pilote aussi à la souris
    selectItem(0);
    refreshSaveDate();
    refreshVolume();
    refreshLayout();
    if (auto* title = doc_->GetElementById("p-title")) title->SetInnerRML(net_ ? "Menu" : "Pause");
    if (net_) notify("Partie à deux : le jeu continue pendant le menu", 3.0f);
    doc_->GetElementById("pause")->SetClass("visible", true);
    SDL_Log("[jeu] pause");
}

// La manette avec laquelle on jouait est débranchée : le jeu continuerait sans joueur.
// On le met en pause, avec un message. (Sans game.rml, pas de menu pause : on ne fait rien.)
void GameScene::onGamepadLost() {
    if (paused_ || !doc_) return;
    SDL_Log("[jeu] manette débranchée : pause automatique");
    openPause();
    notify("Manette débranchée : jeu en pause", 4.0f);
}

void GameScene::closePause() {
    if (!paused_) return;
    paused_ = false;
    app_.sounds().play(UiSound::Back);
    saveVolumeIfChanged();
    audio_.pause(false);
    SDL_HideCursor();
    input_.blockUntilReleased();  // le bouton qui ferme le menu ne doit pas arriver au jeu
    doc_->GetElementById("pause")->SetClass("visible", false);
}

void GameScene::selectItem(int index) {
    const int count = menu_ ? menu_->GetNumChildren() : 0;
    if (count == 0) return;
    index = ((index % count) + count) % count;  // on boucle : bas sur la dernière ligne = première
    if (item_ >= 0 && item_ < count) menu_->GetChild(item_)->SetClass("selected", false);
    item_ = index;
    menu_->GetChild(item_)->SetClass("selected", true);
    refreshHints();
}

void GameScene::activate(Action action) {
    switch (action) {
    case Action::Resume:
        closePause();
        break;
    case Action::Save:
        app_.sounds().play(UiSound::Confirm);
        if (saveState()) refreshSaveDate();  // la nouvelle date confirme la sauvegarde
        break;
    case Action::Volume:
        toggleMute();  // A sur la ligne Volume : couper / rétablir le son
        break;
    case Action::Layout:
        changeLayout(1);  // A sur la ligne Écrans : disposition suivante
        break;
    case Action::SaveAndQuit:
        app_.sounds().play(UiSound::Confirm);
        // Si la sauvegarde échoue, on reste dans le menu : la partie n'est pas perdue
        if (saveState()) app_.showLibrary();
        break;
    }
}

// Sous le titre du jeu : date et heure de la sauvegarde.
void GameScene::refreshSaveDate() {
    auto* el = doc_ ? doc_->GetElementById("p-date") : nullptr;
    if (!el || !saves_) return;
    const std::string text = saves_->exists()
                                 ? "Sauvegardé le " + formatLocalTime(saves_->savedAt(), "%d/%m/%Y à %H:%M")
                                 : "Pas encore de sauvegarde";
    el->SetInnerRML(escapeRml(text));
}

void GameScene::refreshHints() {
    auto* hints = doc_ ? doc_->GetElementById("p-hints") : nullptr;
    if (!hints) return;
    Action a = Action::Resume;
    const bool selected = selectedAction(a);
    if (selected && a == Action::Volume)
        hints->SetInnerRML("<span class=\"key\">←→</span> Régler <span class=\"key\">A</span> Couper / rétablir "
                           "<span class=\"key\">B</span> Reprendre");
    else if (selected && a == Action::Layout)
        hints->SetInnerRML("<span class=\"key\">←→</span> Changer <span class=\"key\">B</span> Reprendre");
    else
        hints->SetInnerRML("<span class=\"key\">A</span> Valider <span class=\"key\">B</span> Reprendre");
}

bool GameScene::selectedAction(Action& out) const {
    int a = 0;
    if (!menu_ || !actionOf(menu_->GetChild(item_), a)) return false;
    out = (Action)a;
    return true;
}

// ---------------------------------------------------------------------------
// Son
// ---------------------------------------------------------------------------
void GameScene::setVolume(int percent) {
    Config& config = app_.config();
    config.volume = SDL_clamp(percent, 0, 100);
    audio_.setVolume(config.volume / 100.0f);
    app_.sounds().play(UiSound::Toggle);
    volumeChanged_ = true;
    refreshVolume();
}

void GameScene::changeVolume(int delta) {
    const int target = SDL_clamp(app_.config().volume + delta, 0, 100);
    setVolume((target + 5) / 10 * 10);  // on retombe toujours sur un segment entier
}

void GameScene::toggleMute() {
    const int v = app_.config().volume;
    if (v > 0) {
        volumeBeforeMute_ = v;
        setVolume(0);
    } else {
        setVolume(volumeBeforeMute_ > 0 ? volumeBeforeMute_ : 100);
    }
}

void GameScene::refreshVolume() {
    if (!doc_) return;
    const int v = app_.config().volume;
    if (auto* value = doc_->GetElementById("volume-value"))
        value->SetInnerRML(v == 0 ? std::string("Muet") : std::to_string(v) + " %");
    // Segment i allumé à partir de i × 10 % (arrondi : 55 % allume 6 segments)
    for (int i = 0; volumeBar_ && i < volumeBar_->GetNumChildren(); ++i)
        volumeBar_->GetChild(i)->SetClass("on", v >= (i + 1) * 10 - 5);
    for (int i = 0; menu_ && i < menu_->GetNumChildren(); ++i) {
        Rml::Element* el = menu_->GetChild(i);
        if (el->GetAttribute<Rml::String>("data-action", "") == "volume") el->SetClass("muted", v == 0);
    }
}

void GameScene::saveVolumeIfChanged() {
    if (!volumeChanged_) return;
    volumeChanged_ = false;
    app_.config().save(app_.paths());
    SDL_Log("[audio] volume enregistré : %d %%", app_.config().volume);
}

// ---------------------------------------------------------------------------
// Disposition des écrans
// ---------------------------------------------------------------------------
// Change la disposition tout de suite (le cœur relit ses options à l'image suivante)
// et la retient pour ce jeu.
void GameScene::changeLayout(int step) {
    layout_ = nextScreenLayout(layout_, step);
    core_->setOption("melonds_screen_layout1", layout_);
    app_.library().setScreenLayout(romPath_, layout_);
    previewFrames_ = 2;  // en pause : le jeu avance de 2 images pour montrer le résultat
    app_.sounds().play(UiSound::Toggle);
    refreshLayout();
    SDL_Log("[écrans] disposition : %s (retenue pour ce jeu)", layout_.c_str());
}

void GameScene::refreshLayout() {
    if (auto* el = doc_ ? doc_->GetElementById("layout-value") : nullptr)
        el->SetInnerRML(escapeRml(screenLayoutName(layout_)));
}

// Écran tactile pour le curseur au stick, selon la disposition et la taille de l'image.
void GameScene::updateTouchArea() {
    const int w = video_.frameWidth(), h = video_.frameHeight();
    if (!w || !h) return;  // pas encore d'image
    if (w == touchFrameW_ && h == touchFrameH_ && layout_ == touchLayout_) return;
    touchFrameW_ = w;
    touchFrameH_ = h;
    touchLayout_ = layout_;
    const SDL_FRect t = touchAreaFor(layout_, w, h);
    input_.setTouchArea(t);
    SDL_Log("[écrans] %s : image %d x %d, écran tactile en %.0f, %.0f (%.0f x %.0f)", layout_.c_str(), w, h, t.x, t.y,
            t.w, t.h);
}

void GameScene::handlePauseEvent(const SDL_Event& e) {
    auto activateSelected = [this] {
        Action a = Action::Resume;
        if (selectedAction(a)) activate(a);
    };
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        switch (e.key.scancode) {
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_BACKSPACE: closePause(); break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE: activateSelected(); break;
        case SDL_SCANCODE_F2: activate(Action::Save); break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        // Disposition DS : A (droite) = valider, B (bas) = reprendre
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST: activateSelected(); break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_START:
        case SDL_GAMEPAD_BUTTON_GUIDE: closePause(); break;
        default: break;
        }
        break;
    default:
        break;  // souris : gérée par RmlUi (ProcessEvent)
    }
}

void GameScene::ProcessEvent(Rml::Event& event) {
    if (!paused_ || event.GetCurrentElement() != menu_) return;
    Rml::Element* target = event.GetTargetElement();
    const bool click = event.GetId() == Rml::EventId::Click;

    // Segment de la barre de volume : règle directement le niveau
    if (click)
        if (Rml::Element* seg = findWithAttribute(target, menu_, "data-level")) {
            setVolume(seg->GetAttribute<int>("data-level", 0) * 100 / kVolumeSegments);
            return;
        }

    // Flèches de la ligne Écrans : disposition précédente / suivante
    if (click)
        if (Rml::Element* arrow = findWithAttribute(target, menu_, "data-step")) {
            changeLayout(arrow->GetAttribute<int>("data-step", 1));
            return;
        }

    // Remonter jusqu'à la ligne du menu survolée ou cliquée
    Rml::Element* row = findWithAttribute(target, menu_, "data-action");
    if (!row) return;
    for (int i = 0; i < menu_->GetNumChildren(); ++i) {
        if (menu_->GetChild(i) != row) continue;
        if (i != item_) selectItem(i);
        int a = 0;
        if (click && actionOf(row, a)) activate((Action)a);
        return;
    }
}

// ---------------------------------------------------------------------------
// Boucle
// ---------------------------------------------------------------------------
void GameScene::handleEvent(const SDL_Event& e) {
    if (paused_) {
        handlePauseEvent(e);
        return;
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        switch (e.key.scancode) {
        case SDL_SCANCODE_ESCAPE: openPause(); break;
        case SDL_SCANCODE_F2: saveState(); break;
        case SDL_SCANCODE_F4:
            // Revenir en arrière d'un seul côté casserait la partie de l'autre joueur
            if (net_ && net_->connected()) notify("Chargement impossible pendant une partie à deux");
            else loadState();
            break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        // Menu pause : bouton Guide, ou Select + Start
        SDL_Gamepad* pad = app_.gamepad();
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE ||
            (pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK) &&
             SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)))
            openPause();
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        input_.onMouseEvent(app_.renderer(), video_.dst(), e, video_.frameWidth(), video_.frameHeight());
        break;
    default:
        break;
    }
}

void GameScene::update(float dt) {
    if (osdTimer_ > 0.0f) {
        osdTimer_ -= dt;
        if (osdTimer_ <= 0.0f && doc_)
            if (auto* osd = doc_->GetElementById("osd")) osd->SetClass("visible", false);
    }
    input_.setGamepad(app_.gamepad());  // suit les branchements/débranchements
    // Partie à deux : connexion et paquets reçus, même en pause (sinon l'autre joueur
    // nous croirait partis au bout de quelques secondes).
    if (net_) {
        net_->update();
        refreshDelay();
    }

    if (paused_) {  // le jeu est figé : seule la navigation du menu avance
        int dx = 0, dy = 0;
        if (nav_.update(dt, app_.gamepad(), dx, dy)) {
            if (dy) {
                app_.sounds().play(UiSound::Move);
                selectItem(item_ + dy);
            }
            // Gauche / droite : règle le volume sur la ligne Volume
            Action a = Action::Resume;
            if (dx && selectedAction(a) && a == Action::Volume) changeVolume(dx * 10);
            if (dx && selectedAction(a) && a == Action::Layout) changeLayout(dx);
        }
        // Partie à deux : le jeu tourne derrière le menu, sans nos commandes (inputState renvoie 0)
        if (net_) {
            updateTouchArea();
            core_->netFramePoll();
            core_->runFrame();
            return;
        }
        // Aperçu d'une nouvelle disposition derrière le menu : quelques images, sans
        // aucune entrée (le A qui a servi dans le menu ne doit pas arriver au jeu).
        if (previewFrames_ > 0) {
            --previewFrames_;
            input_.blockUntilReleased();
            core_->runFrame();
            updateTouchArea();
        }
        return;
    }

    input_.updateBlock();
    updateTouchArea();
    input_.updateStick(dt);
    core_->netFramePoll();
    core_->runFrame();

    if (loadPending_) {  // la console est prête après la 1re image : on reprend la partie
        loadPending_ = false;
        loadState();
    }
}

void GameScene::render() {
    video_.render();  // en pause, la dernière image reste affichée (assombrie par le menu)
    if (!paused_) input_.drawCursor(app_.renderer(), video_.dst(), video_.frameWidth());
}
