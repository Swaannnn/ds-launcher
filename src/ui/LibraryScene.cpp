#include "ui/LibraryScene.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <numeric>

#include "app/App.h"
#include "app/UiSounds.h"
#include "app/Utf8Path.h"
#include "core/SaveManager.h"
#include "library/Library.h"
#include "ui/NetplayPanel.h"
#include "ui/SettingsPanel.h"
#include "ui/UiText.h"

namespace {

// Résultat de la boîte « Choisir un dossier ». SDL peut appeler le callback depuis
// un autre thread : on protège avec un mutex, et la scène vient lire le résultat
// dans update(). L'état est global pour rester valide quoi qu'il arrive à la scène.
struct FolderDialogResult {
    std::mutex mutex;
    bool done = false;
    std::string path;  // vide = annulé ou erreur
};
FolderDialogResult g_folderDialog;

void SDLCALL onFolderChosen(void* /*userdata*/, const char* const* filelist, int /*filter*/) {
    std::lock_guard<std::mutex> lock(g_folderDialog.mutex);
    g_folderDialog.done = true;
    g_folderDialog.path.clear();
    if (!filelist) SDL_Log("[library] boîte de dialogue en erreur : %s", SDL_GetError());
    else if (filelist[0]) g_folderDialog.path = filelist[0];  // UTF-8
}

std::string formatPlayTime(int64_t seconds, bool everPlayed) {
    if (seconds < 60) return everPlayed ? "moins d'une minute" : "jamais joué";
    int64_t h = seconds / 3600, m = (seconds % 3600) / 60;
    char buf[64];
    if (h > 0) SDL_snprintf(buf, sizeof(buf), "%lld h %02lld min", (long long)h, (long long)m);
    else SDL_snprintf(buf, sizeof(buf), "%lld min", (long long)m);
    return buf;
}

std::string formatDate(int64_t unixTime) { return formatLocalTime(unixTime, "%d/%m/%Y"); }

// Nom affiché de chaque tri (Config::librarySort)
const char* sortName(const std::string& sort) {
    if (sort == "recent") return "Récents";
    if (sort == "playtime") return "Plus joués";
    return "A–Z";
}

}  // namespace

LibraryScene::LibraryScene(App& app) : Scene(app) {}

LibraryScene::~LibraryScene() {
    settings_.reset();  // leurs documents d'abord
    netplay_.reset();
    // Close() ne détruit le document qu'un peu plus tard : RmlUi préviendrait alors cette
    // scène, déjà détruite, que ses écouteurs sont retirés (plantage à la fermeture). On les
    // retire donc nous-mêmes maintenant.
    if (grid_) {
        grid_->RemoveEventListener(Rml::EventId::Click, this);
        grid_->RemoveEventListener(Rml::EventId::Dblclick, this);
    }
    for (Rml::Element* button : {settingsButton_, sortButton_, duoButton_})
        if (button) button->RemoveEventListener(Rml::EventId::Click, this);
    if (doc_) doc_->Close();
}

bool LibraryScene::load() {
    const std::string file = app_.paths().assets + "ui/library.rml";
    doc_ = app_.ui()->LoadDocument(file);
    if (!doc_) {
        SDL_Log("[ui] document introuvable : %s", file.c_str());
        return false;
    }
    grid_ = doc_->GetElementById("games");
    grid_->AddEventListener(Rml::EventId::Click, this);
    grid_->AddEventListener(Rml::EventId::Dblclick, this);
    settingsButton_ = doc_->GetElementById("settings");
    if (settingsButton_) settingsButton_->AddEventListener(Rml::EventId::Click, this);
    sortButton_ = doc_->GetElementById("sort");
    if (sortButton_) sortButton_->AddEventListener(Rml::EventId::Click, this);
    duoButton_ = doc_->GetElementById("duo");
    if (duoButton_) duoButton_->AddEventListener(Rml::EventId::Click, this);

    // Panneau « Jouer à deux » : lance le jeu sélectionné en hôte ou en invité
    duoGames_.load(app_.paths().assets + "multiplayer.json");
    netplay_ = std::make_unique<NetplayPanel>(app_);
    if (netplay_->load()) {
        netplay_->onLaunch = [this](const NetplayRequest& request) {
            if (gameCount_ == 0) return;
            netplay_->close();
            app_.startGame(game(selected_).path, request);
        };
    } else {
        netplay_.reset();
    }

    // Écran Réglages : c'est là que se trouvent le choix du dossier et l'actualisation
    settings_ = std::make_unique<SettingsPanel>(app_);
    if (settings_->load()) {
        settings_->onChooseRomFolder = [this] { chooseRomDirectory(); };
        settings_->onRescan = [this] { rescan(); };
    } else {
        settings_.reset();
    }
    return true;
}

void LibraryScene::onEnter() {
    rebuild();
    doc_->Show();
}

void LibraryScene::onExit() {
    if (settings_) settings_->close();
    if (netplay_) netplay_->close();
    doc_->Hide();
}

void LibraryScene::openSettings() {
    if (!settings_) return;
    app_.sounds().play(UiSound::Confirm);
    settings_->open();
}

void LibraryScene::openNetplay() {
    if (!netplay_ || gameCount_ == 0) return;
    const GameEntry& g = game(selected_);
    const MultiplayerGames::Game* duo = duoGames_.find(g.gameCode);
    if (!duo) {
        showMessage("Pas de mode à deux connu pour ce jeu", 2.5f);
        return;
    }
    app_.sounds().play(UiSound::Confirm);
    netplay_->open(g.name, duo->mode + (duo->tested ? "" : " (non testé)"));
}

bool LibraryScene::panelOpen() const {
    return (settings_ && settings_->isOpen()) || (netplay_ && netplay_->isOpen());
}

void LibraryScene::showMessage(const std::string& text, float seconds, bool error) {
    if (auto* toast = doc_->GetElementById("toast")) {
        toast->SetInnerRML(escapeRml(text));
        toast->SetClass("visible", true);
        toast->SetClass("error", error);
        messageTimer_ = seconds;
    }
}

GameEntry& LibraryScene::game(int position) { return app_.library().games()[order_[position]]; }

// Ordre d'affichage : les favoris d'abord, puis selon le tri choisi. À égalité, l'ordre
// alphabétique de la bibliothèque est conservé (tri « stable »).
void LibraryScene::sortOrder() {
    const auto& games = app_.library().games();
    order_.resize(games.size());
    std::iota(order_.begin(), order_.end(), 0);  // 0, 1, 2... : l'ordre A-Z
    const std::string& sort = app_.config().librarySort;
    std::stable_sort(order_.begin(), order_.end(), [&](int a, int b) {
        const GameEntry& x = games[a];
        const GameEntry& y = games[b];
        if (x.favorite != y.favorite) return x.favorite;
        if (sort == "recent" && x.lastPlayed != y.lastPlayed) return x.lastPlayed > y.lastPlayed;
        if (sort == "playtime" && x.playSeconds != y.playSeconds) return x.playSeconds > y.playSeconds;
        return false;
    });
}

// Jaquette facultative : covers/<code du jeu>.png. Le code ne doit contenir que des
// lettres et des chiffres (les chemins d'images RmlUi n'acceptent pas tout).
std::string LibraryScene::coverFile(const GameEntry& g) const {
    if (g.gameCode.empty()) return "";
    for (char c : g.gameCode)
        if (!SDL_isalnum((unsigned char)c)) return "";
    const std::string file = g.gameCode + ".png";
    std::error_code ec;
    return std::filesystem::exists(toPath(app_.paths().covers + file), ec) ? file : "";
}

void LibraryScene::rebuild() {
    gameCount_ = (int)app_.library().games().size();
    sortOrder();

    std::string rml;
    for (int i = 0; i < gameCount_; ++i) {
        const GameEntry& g = game(i);
        rml += "<div class=\"card" + std::string(g.favorite ? " favorite" : "") + "\" data-index=\"" +
               std::to_string(i) + "\">";
        // Étoile : pleine pour un favori ; sinon visible au survol, pour cliquer dessus
        rml += "<div class=\"star\" data-star=\"1\">★</div>";
        if (const std::string cover = coverFile(g); !cover.empty())
            rml += "<div class=\"art\"><img class=\"cover\" src=\"../../covers/" + cover + "\"/></div>";
        else if (!g.iconFile.empty())
            rml += "<img class=\"icon\" src=\"../../cache/icons/" + g.iconFile + "\"/>";
        else
            rml += "<div class=\"icon noicon\">DS</div>";
        rml += "<div class=\"name\">" + escapeRml(g.name) + "</div></div>";
    }
    grid_->SetInnerRML(rml);

    doc_->GetElementById("count")->SetInnerRML(
        std::to_string(gameCount_) + (gameCount_ > 1 ? " jeux" : " jeu"));
    if (sortButton_) sortButton_->SetInnerRML(escapeRml(std::string("Tri : ") + sortName(app_.config().librarySort)));

    const std::string& dir = app_.config().romDirectory;

    auto* empty = doc_->GetElementById("empty");
    empty->SetClass("visible", gameCount_ == 0);
    if (gameCount_ == 0)
        empty->SetInnerRML("Aucun jeu trouvé dans :<br/><span class=\"path\">" + escapeRml(dir) +
                           "</span><br/>Ouvre les <b>Réglages</b> (<b>X</b> / <b>Échap</b>) pour choisir ton "
                           "dossier de ROMs, ou pour actualiser après avoir ajouté des fichiers <b>.nds</b>.");

    // Retrouver le jeu sélectionné avant le rebuild (il a pu changer de place)
    int index = 0;
    for (int i = 0; i < gameCount_; ++i)
        if (game(i).path == selectedPath_) { index = i; break; }
    selected_ = -1;
    select(index);
}

void LibraryScene::select(int index) {
    if (gameCount_ == 0) {
        doc_->GetElementById("d-title")->SetInnerRML("");
        doc_->GetElementById("d-meta")->SetInnerRML("");
        updatePreview(-1);
        return;
    }
    index = SDL_clamp(index, 0, gameCount_ - 1);
    if (selected_ >= 0 && selected_ < grid_->GetNumChildren())
        grid_->GetChild(selected_)->SetClass("selected", false);
    selected_ = index;

    Rml::Element* card = grid_->GetChild(index);
    card->SetClass("selected", true);
    card->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
                                                    Rml::ScrollBehavior::Smooth));

    const GameEntry& g = game(index);
    selectedPath_ = g.path;
    doc_->GetElementById("d-title")->SetInnerRML((g.favorite ? "<span class=\"accent\">★</span> " : "") +
                                                 escapeRml(g.name));

    std::string meta = escapeRml(g.publisher.empty() ? g.gameCode : g.publisher + " · " + g.gameCode);
    meta += "<br/>Temps de jeu : " + formatPlayTime(g.playSeconds, g.lastPlayed > 0);
    if (g.lastPlayed > 0) meta += " · Dernière partie : " + formatDate(g.lastPlayed);
    // Mode à deux : bouton, aide et ligne d'info seulement pour les jeux qui en ont un
    const MultiplayerGames::Game* duo = duoGames_.find(g.gameCode);
    if (duo) meta += " · À deux : " + escapeRml(duo->mode) + (duo->tested ? "" : " (non testé)");
    if (duoButton_) duoButton_->SetClass("hidden", !duo);
    if (auto* hint = doc_->GetElementById("hint-duo")) hint->SetClass("hidden", !duo);
    doc_->GetElementById("d-meta")->SetInnerRML(meta);
    updatePreview(index);
}

// Colonne de droite : miniature et date de la sauvegarde du jeu sélectionné.
// La miniature change de nom à chaque sauvegarde (cache d'images de RmlUi) : après une
// partie, le retour à la bibliothèque (rebuild -> select) affiche donc la nouvelle image.
void LibraryScene::updatePreview(int index) {
    Rml::Element* preview = doc_->GetElementById("preview");
    Rml::Element* thumb = doc_->GetElementById("pv-thumb");
    Rml::Element* date = doc_->GetElementById("pv-date");
    if (!preview || !thumb || !date) return;
    preview->SetClass("hidden", index < 0);
    if (index < 0) return;

    const GameEntry& g = game(index);
    const SaveManager saves(app_.paths().saves, g.path, g.gameCode);  // ne touche pas au disque
    if (!saves.exists()) {
        thumb->SetInnerRML("<div class=\"none\">Pas encore de sauvegarde</div>");
        date->SetInnerRML("Sauvegardez depuis le menu pause.");
        return;
    }
    const std::string image = saves.thumbnailUiPath();
    if (image.empty())
        thumb->SetInnerRML("<div class=\"none\">Aperçu indisponible</div>");
    else
        thumb->SetInnerRML("<div class=\"frame\"><img class=\"shot\" src=\"" + image + "\"/></div>");
    date->SetInnerRML(escapeRml("Le " + formatLocalTime(saves.savedAt(), "%d/%m/%Y à %H:%M")));
}

int LibraryScene::columns() {
    // Nombre de cartes qui partagent la position verticale de la première
    if (gameCount_ == 0) return 1;
    float top = grid_->GetChild(0)->GetAbsoluteTop();
    int cols = 0;
    for (int i = 0; i < gameCount_; ++i) {
        if (std::fabs(grid_->GetChild(i)->GetAbsoluteTop() - top) > 1.0f) break;
        ++cols;
    }
    return cols > 0 ? cols : 1;
}

void LibraryScene::move(int dx, int dy) {
    if (gameCount_ == 0) return;
    int target = selected_ + dx + dy * columns();
    if (target < 0 || target >= gameCount_) {
        if (dy == 0) return;                // gauche/droite : on s'arrête aux bords
        target = SDL_clamp(target, 0, gameCount_ - 1);  // bas sur la dernière ligne incomplète
    }
    if (target == selected_) return;
    app_.sounds().play(UiSound::Move);
    select(target);
}

void LibraryScene::launchSelected() {
    if (gameCount_ == 0) return;
    app_.sounds().play(UiSound::Confirm);
    app_.startGame(game(selected_).path);  // la sauvegarde éventuelle est chargée par la scène de jeu
}

void LibraryScene::toggleFavorite() {
    if (gameCount_ == 0) return;
    GameEntry& g = game(selected_);
    app_.library().setFavorite(g.path, !g.favorite);
    app_.sounds().play(UiSound::Toggle);
    SDL_Log("[library] %s : %s", g.favorite ? "favori ajouté" : "favori retiré", g.name.c_str());
    showMessage(g.favorite ? "Ajouté aux favoris" : "Retiré des favoris", 2.0f);
    rebuild();  // les favoris passent en tête ; la sélection suit le jeu
}

void LibraryScene::cycleSort() {
    std::string& sort = app_.config().librarySort;
    sort = sort == "name" ? "recent" : sort == "recent" ? "playtime" : "name";
    app_.config().save(app_.paths());
    app_.sounds().play(UiSound::Toggle);
    SDL_Log("[library] tri : %s", sort.c_str());
    rebuild();
    showMessage(std::string("Tri : ") + sortName(sort), 2.0f);
}

void LibraryScene::rescan() {
    // settings.json a pu être modifié à la main pendant que le launcher tourne :
    // on relit le dossier des ROMs avant de rescanner.
    Config& config = app_.config();
    const std::string onDisk = Config::loadOrCreate(app_.paths()).romDirectory;
    if (!onDisk.empty() && onDisk != config.romDirectory) {
        SDL_Log("[library] dossier de ROMs relu dans settings.json : %s", onDisk.c_str());
        config.romDirectory = onDisk;
    }

    app_.library().scan(config.romDirectory);
    rebuild();
    showMessage("Bibliothèque actualisée : " + std::to_string(gameCount_) + (gameCount_ > 1 ? " jeux" : " jeu"),
                3.0f);
}

void LibraryScene::chooseRomDirectory() {
    if (dialogOpen_) return;
    {
        std::lock_guard<std::mutex> lock(g_folderDialog.mutex);
        g_folderDialog.done = false;
        g_folderDialog.path.clear();
    }
    // La boîte s'ouvre sur le dossier actuel. Windows préfère les '\'.
    dialogStart_ = app_.config().romDirectory;
#ifdef _WIN32
    for (char& c : dialogStart_) if (c == '/') c = '\\';
#endif
    dialogOpen_ = true;
    SDL_Log("[library] choix du dossier de ROMs...");
    // Asynchrone : la fonction rend la main tout de suite, le résultat arrive dans onFolderChosen
    SDL_ShowOpenFolderDialog(onFolderChosen, nullptr, app_.window(), dialogStart_.c_str(), false);
}

void LibraryScene::pollFolderDialog() {
    std::string chosen;
    {
        std::lock_guard<std::mutex> lock(g_folderDialog.mutex);
        if (!g_folderDialog.done) return;
        g_folderDialog.done = false;
        chosen = g_folderDialog.path;
    }
    dialogOpen_ = false;
    if (chosen.empty()) SDL_Log("[library] choix du dossier annulé");
    else applyRomDirectory(chosen);
}

void LibraryScene::applyRomDirectory(const std::string& dirIn) {
    const std::string dir = fromPath(toPath(dirIn));  // normalise les '\' en '/'
    Config& config = app_.config();
    config.romDirectory = dir;
    config.save(app_.paths());
    SDL_Log("[library] nouveau dossier de ROMs : %s", dir.c_str());

    selectedPath_.clear();
    app_.library().scan(dir);
    rebuild();
    showMessage(std::to_string(gameCount_) + (gameCount_ > 1 ? " jeux trouvés" : " jeu trouvé") + " dans " + dir);
}

void LibraryScene::handleEvent(const SDL_Event& e) {
    if (dialogOpen_) return;  // la boîte de dialogue a la main
    if (settings_ && settings_->isOpen()) {  // les réglages ont la main
        settings_->handleEvent(e);
        return;
    }
    if (netplay_ && netplay_->isOpen()) {  // le panneau « Jouer à deux » aussi
        netplay_->handleEvent(e);
        return;
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        if (e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_KP_ENTER) launchSelected();
        if (e.key.scancode == SDL_SCANCODE_ESCAPE) openSettings();
        if (e.key.scancode == SDL_SCANCODE_F) toggleFavorite();
        if (e.key.scancode == SDL_SCANCODE_T) cycleSort();
        if (e.key.scancode == SDL_SCANCODE_D) openNetplay();
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        // Disposition DS : A = droite (jouer), Y = gauche (favori), X = haut (réglages), R = à deux
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_START: launchSelected(); break;
        case SDL_GAMEPAD_BUTTON_WEST: toggleFavorite(); break;
        case SDL_GAMEPAD_BUTTON_NORTH: openSettings(); break;
        case SDL_GAMEPAD_BUTTON_BACK: cycleSort(); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: openNetplay(); break;
        default: break;
        }
        break;
    default:
        break;
    }
}

void LibraryScene::update(float dt) {
    // Message temporaire (toast)
    if (messageTimer_ > 0.0f) {
        messageTimer_ -= dt;
        if (messageTimer_ <= 0.0f)
            if (auto* toast = doc_->GetElementById("toast")) toast->SetClass("visible", false);
    }

    if (dialogOpen_) {  // pas de navigation tant que la boîte de dialogue est ouverte
        pollFolderDialog();
        return;
    }
    if (settings_ && settings_->isOpen()) {
        settings_->update(dt);
        return;
    }
    if (netplay_ && netplay_->isOpen()) {
        netplay_->update(dt);
        return;
    }

    // Flèches, croix, stick gauche (avec répétition quand on maintient)
    int dx = 0, dy = 0;
    if (nav_.update(dt, app_.gamepad(), dx, dy)) move(dx, dy);
}

void LibraryScene::ProcessEvent(Rml::Event& event) {
    if (dialogOpen_ || panelOpen()) return;
    if (event.GetCurrentElement() == settingsButton_) {
        openSettings();
        return;
    }
    if (event.GetCurrentElement() == duoButton_) {
        openNetplay();
        return;
    }
    if (event.GetCurrentElement() == sortButton_) {
        cycleSort();
        return;
    }
    // Remonter jusqu'à la carte cliquée
    Rml::Element* target = event.GetTargetElement();
    Rml::Element* el = target;
    while (el && el != grid_ && !el->HasAttribute("data-index")) el = el->GetParentNode();
    if (!el || el == grid_) return;
    int index = el->GetAttribute<int>("data-index", -1);
    if (index < 0) return;

    select(index);
    if (target && target->HasAttribute("data-star")) {  // clic sur l'étoile : favori
        if (event.GetId() == Rml::EventId::Click) toggleFavorite();
        return;
    }
    if (event.GetId() == Rml::EventId::Dblclick) launchSelected();
}
