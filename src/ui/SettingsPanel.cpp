#include "ui/SettingsPanel.h"

#include <RmlUi/Core.h>

#include "app/App.h"
#include "app/Autostart.h"
#include "app/DiscordPresence.h"
#include "app/UiSounds.h"
#include "app/Version.h"
#include "core/ScreenLayout.h"
#include "library/Library.h"
#include "ui/UiText.h"

namespace {
// Attribut data-setting des lignes de settings.rml, dans l'ordre de SettingsPanel::Setting.
const char* const kSettingNames[] = {"volume",    "uisounds", "layout",    "fullscreen", "autostart",
                                     "discord",   "romfolder", "covers", "rescan"};

// Remonte depuis 'el' jusqu'au premier élément qui porte l'attribut 'attr' (sans dépasser 'stop').
Rml::Element* findWithAttribute(Rml::Element* el, Rml::Element* stop, const char* attr) {
    for (; el && el != stop; el = el->GetParentNode())
        if (el->HasAttribute(attr)) return el;
    return nullptr;
}
}  // namespace

SettingsPanel::SettingsPanel(App& app) : app_(app) {}

SettingsPanel::~SettingsPanel() {
    if (!doc_) return;
    if (auto* overlay = doc_->GetElementById("overlay")) {
        overlay->RemoveEventListener(Rml::EventId::Click, this);
        overlay->RemoveEventListener(Rml::EventId::Mousemove, this);
    }
    doc_->Close();
}

bool SettingsPanel::load() {
    const std::string file = app_.paths().assets + "ui/settings.rml";
    doc_ = app_.ui()->LoadDocument(file);
    if (!doc_) {
        SDL_Log("[ui] document introuvable : %s", file.c_str());
        return false;
    }

    if (auto* version = doc_->GetElementById("s-version"))
        version->SetInnerRML(std::string("DS Launcher ") + kAppVersion);

    // Repère les lignes (les titres de section n'ont pas d'attribut data-setting)
    Rml::Element* list = doc_->GetElementById("list");
    for (int i = 0; list && i < list->GetNumChildren(); ++i) {
        Rml::Element* el = list->GetChild(i);
        const Rml::String name = el->GetAttribute<Rml::String>("data-setting", "");
        if (name.empty()) continue;
        int s = -1;
        for (int k = 0; k < (int)SDL_arraysize(kSettingNames); ++k)
            if (name == kSettingNames[k]) s = k;
        if (s < 0) {
            SDL_Log("[ui] réglage inconnu dans settings.rml : '%s'", name.c_str());
            continue;
        }

        // Valeur : « ‹ texte › » (flèches cliquables), ou un simple texte pour les actions
        Rml::Element* value = el->QuerySelector(".value");
        if (!value) continue;
        if (isAction((Setting)s)) {
            value->SetInnerRML("<span class=\"path\"></span>");
        } else {
            value->SetInnerRML("<span class=\"arrow\" data-step=\"-1\">‹</span><span class=\"text\"></span>"
                               "<span class=\"arrow\" data-step=\"1\">›</span>");
        }
        rows_.push_back({(Setting)s, el, value->GetChild(value->GetNumChildren() == 1 ? 0 : 1), ""});
    }

    // Souris : survol = sélection, clic = changer ; clic sur le fond sombre = fermer.
    // Mousemove et pas Mouseover : RmlUi envoie aussi Mouseover quand le contenu change sous
    // une souris immobile, ce qui volerait la sélection faite à la manette ou au clavier.
    if (auto* overlay = doc_->GetElementById("overlay")) {
        overlay->AddEventListener(Rml::EventId::Click, this);
        overlay->AddEventListener(Rml::EventId::Mousemove, this);
    }
    return !rows_.empty();
}

void SettingsPanel::open() {
    if (!doc_ || open_) return;
    open_ = true;
    const int v = app_.config().volume;
    if (v > 0) volumeBeforeMute_ = v;
    autostart_ = Autostart::isEnabled();  // le registre a pu changer depuis la dernière fois
    refreshValues();
    select(selected_);
    doc_->Show();
    doc_->PullToFront();  // au-dessus de la bibliothèque
    SDL_Log("[réglages] ouverts");
}

void SettingsPanel::close() {
    if (!open_) return;
    open_ = false;
    app_.sounds().play(UiSound::Back);
    doc_->Hide();
    SDL_Log("[réglages] fermés");
}

// ---------------------------------------------------------------------------
// Sélection et changement des valeurs
// ---------------------------------------------------------------------------
void SettingsPanel::select(int index) {
    const int count = (int)rows_.size();
    if (count == 0) return;
    index = ((index % count) + count) % count;  // on boucle : bas sur la dernière ligne = première
    rows_[selected_].element->SetClass("selected", false);
    selected_ = index;
    rows_[selected_].element->SetClass("selected", true);
    refreshDescription();
}

void SettingsPanel::change(int step) {
    const Setting s = rows_[selected_].setting;
    if (isAction(s)) return;  // pas de valeur à faire défiler
    apply(s, step);
}

void SettingsPanel::activate() {
    const Setting s = rows_[selected_].setting;
    Config& config = app_.config();
    if (isAction(s)) app_.sounds().play(UiSound::Confirm);  // les valeurs ont leur son dans apply()
    switch (s) {
    case Setting::RomFolder:
        if (onChooseRomFolder) onChooseRomFolder();
        return;
    case Setting::Covers: {
        // Ouvre le dossier dans l'Explorateur de Windows (adresse file:///...)
        const std::string url = "file:///" + app_.paths().covers;
        if (!SDL_OpenURL(url.c_str())) SDL_Log("[réglages] dossier des jaquettes non ouvert : %s", SDL_GetError());
        return;
    }
    case Setting::Rescan:
        if (onRescan) onRescan();  // le nombre de jeux affiché se met à jour tout seul
        return;
    case Setting::Volume:  // A : couper / rétablir le son, comme dans le menu pause
        if (config.volume > 0) {
            volumeBeforeMute_ = config.volume;
            apply(s, -config.volume / 10);
        } else {
            apply(s, volumeBeforeMute_ / 10);
        }
        return;
    default:
        apply(s, 1);  // réglage Oui / Non : A inverse la valeur
        return;
    }
}

// Applique le changement, l'enregistre dans settings.json et l'écrit dans la console.
void SettingsPanel::apply(Setting s, int step) {
    Config& config = app_.config();
    switch (s) {
    case Setting::Volume: {
        const int target = SDL_clamp(config.volume + step * 10, 0, 100);
        config.volume = (target + 5) / 10 * 10;  // toujours un multiple de 10
        break;
    }
    case Setting::Fullscreen:
        app_.setLibraryFullscreen(!config.fullscreen);  // appliqué tout de suite à la fenêtre
        break;
    case Setting::ScreenLayout:
        config.screenLayout = nextScreenLayout(config.screenLayout, step);
        break;
    case Setting::UiSounds:
        config.uiSounds = !config.uiSounds;
        app_.sounds().setEnabled(config.uiSounds);
        break;
    case Setting::Autostart:
        Autostart::setEnabled(!autostart_);
        autostart_ = Autostart::isEnabled();  // on affiche ce que le registre contient vraiment
        break;
    case Setting::Discord:
        config.discordStatus = !config.discordStatus;  // lu au lancement de chaque jeu
        break;
    case Setting::RomFolder:
    case Setting::Covers:
    case Setting::Rescan:
        return;  // actions, pas de valeur
    }
    config.save(app_.paths());
    app_.sounds().play(UiSound::Toggle);  // muet si on vient de couper les sons
    SDL_Log("[réglages] %s : %s", kSettingNames[(int)s], valueText(s).c_str());
    refreshValues();
    refreshDescription();  // certaines explications dépendent de la valeur
}

std::string SettingsPanel::valueText(Setting s) const {
    const Config& c = app_.config();
    switch (s) {
    case Setting::Volume:     return c.volume == 0 ? "Muet" : std::to_string(c.volume) + " %";
    case Setting::Fullscreen: return c.fullscreen ? "Oui" : "Non";
    case Setting::UiSounds: return c.uiSounds ? "Oui" : "Non";
    case Setting::Autostart: return autostart_ ? "Oui" : "Non";
    case Setting::Discord: return c.discordStatus ? "Oui" : "Non";
    case Setting::ScreenLayout: return screenLayoutName(c.screenLayout);
    case Setting::RomFolder: return c.romDirectory;
    case Setting::Covers: return app_.paths().covers;
    case Setting::Rescan: {
        const size_t n = app_.library().games().size();
        return std::to_string(n) + (n > 1 ? " jeux" : " jeu");
    }
    }
    return "";
}

// Met à jour les valeurs affichées. Appelé à chaque image : la config peut changer
// ailleurs (F11, choix du dossier, actualisation). On ne touche au texte que s'il a changé.
void SettingsPanel::refreshValues() {
    for (Row& row : rows_) {
        const std::string text = valueText(row.setting);
        if (text == row.shown || !row.text) continue;
        row.shown = text;
        row.text->SetInnerRML(escapeRml(text));
    }
}

// Explication du réglage sélectionné, et aides adaptées en bas du panneau.
void SettingsPanel::refreshDescription() {
    std::string desc, hints;
    switch (rows_[selected_].setting) {
    case Setting::Volume:
        desc = "Volume du son des jeux. Il se règle aussi en jeu, dans le menu pause.";
        hints = "<span class=\"key\">←→</span> Régler <span class=\"key\">A</span> Couper / rétablir";
        break;
    case Setting::Autostart:
        desc = "Ouvre DS Launcher à l'ouverture de ta session Windows. Avec « Bibliothèque en plein écran », "
               "le PC démarre comme une console.";
        break;
    case Setting::Discord:
        desc = "Pendant une partie, ton profil Discord affiche le titre du jeu et le temps écoulé. Discord doit "
               "être ouvert sur ce PC.";
        if (!*kDiscordAppId) desc = "Pas encore actif : l'identifiant de l'application Discord manque dans cette version.";
        break;
    case Setting::UiSounds:
        desc = "Petits sons quand on se déplace ou valide dans la bibliothèque, les réglages et le menu pause.";
        break;
    case Setting::Fullscreen:
        desc = "La bibliothèque occupe tout l'écran (comme la touche F11). Les jeux, eux, sont toujours en "
               "plein écran.";
        break;
    case Setting::ScreenLayout:
        desc = std::string(kScreenLayouts[screenLayoutIndex(app_.config().screenLayout)].description) +
               " En jeu, la ligne « Écrans » du menu pause en choisit une autre, retenue pour ce jeu seulement.";
        break;
    case Setting::RomFolder:
        desc = "Dossier où sont cherchés les jeux .nds (sous-dossiers compris).";
        hints = "<span class=\"key\">A</span> Choisir un autre dossier";
        break;
    case Setting::Covers:
        desc = "Pour remplacer l'icône d'un jeu par sa jaquette : une image PNG nommée avec le code du jeu "
               "(affiché sous son titre, par exemple A2DP.png), puis « Actualiser la bibliothèque ».";
        hints = "<span class=\"key\">A</span> Ouvrir le dossier";
        break;
    case Setting::Rescan:
        desc = "Cherche à nouveau les jeux dans le dossier des ROMs : à faire après avoir ajouté ou supprimé "
               "des fichiers .nds.";
        hints = "<span class=\"key\">A</span> Actualiser";
        break;
    }
    if (hints.empty()) hints = "<span class=\"key\">←→</span> Changer";
    hints += " <span class=\"key\">B</span> Retour";

    if (auto* el = doc_->GetElementById("s-desc")) el->SetInnerRML(escapeRml(desc));
    if (auto* el = doc_->GetElementById("s-hints")) el->SetInnerRML(hints);
}

// ---------------------------------------------------------------------------
// Entrées
// ---------------------------------------------------------------------------
void SettingsPanel::handleEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        switch (e.key.scancode) {
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_BACKSPACE: close(); break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE: activate(); break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        // Disposition DS : A (droite) = valider ; B (bas), X (haut, qui ouvre) ou Start = fermer
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST: activate(); break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_NORTH:
        case SDL_GAMEPAD_BUTTON_START: close(); break;
        default: break;
        }
        break;
    default:
        break;  // souris : gérée par RmlUi (ProcessEvent)
    }
}

void SettingsPanel::update(float dt) {
    if (!open_) return;
    int dx = 0, dy = 0;
    if (nav_.update(dt, app_.gamepad(), dx, dy)) {
        if (dy) {
            app_.sounds().play(UiSound::Move);
            select(selected_ + dy);
        }
        if (dx) change(dx);
    }
    refreshValues();
}

void SettingsPanel::ProcessEvent(Rml::Event& event) {
    if (!open_) return;
    Rml::Element* overlay = event.GetCurrentElement();
    Rml::Element* target = event.GetTargetElement();
    const bool click = event.GetId() == Rml::EventId::Click;

    // Clic sur le fond assombri, en dehors du panneau : on ferme
    if (click && target == overlay) {
        close();
        return;
    }
    Rml::Element* rowEl = findWithAttribute(target, overlay, "data-setting");
    if (!rowEl) return;
    for (int i = 0; i < (int)rows_.size(); ++i) {
        if (rows_[i].element != rowEl) continue;
        if (i != selected_) select(i);
        if (!click) return;
        // Clic sur une flèche : valeur précédente / suivante ; ailleurs sur la ligne : comme A
        if (Rml::Element* arrow = findWithAttribute(target, rowEl, "data-step"))
            change(arrow->GetAttribute<int>("data-step", 1));
        else
            activate();
        return;
    }
}
