#include "ui/NetplayPanel.h"

#include <RmlUi/Core.h>

#include "app/App.h"
#include "app/UiSounds.h"
#include "ui/UiText.h"

namespace {
// Attribut data-row des lignes de netplay.rml, dans l'ordre de NetplayPanel::Row.
const char* const kRowNames[] = {"name", "host", "address", "join"};

constexpr size_t kMaxNameChars = 10;     // le pseudo d'une DS fait 10 caractères au plus
constexpr size_t kMaxAddressBytes = 64;  // nom d'hôte ou adresse IP, avec « :port »

// Nombre de caractères d'un texte UTF-8 (on ne compte pas les octets de continuation)
size_t utf8Length(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

// Caractères acceptés dans une adresse : lettres, chiffres, '.', ':' et '-'
bool addressChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == ':' ||
           c == '-';
}

Rml::Element* findWithAttribute(Rml::Element* el, Rml::Element* stop, const char* attr) {
    for (; el && el != stop; el = el->GetParentNode())
        if (el->HasAttribute(attr)) return el;
    return nullptr;
}

std::string key(const char* name) { return std::string("<span class=\"key\">") + name + "</span> "; }
}  // namespace

NetplayPanel::NetplayPanel(App& app) : app_(app) {}

NetplayPanel::~NetplayPanel() {
    if (editing_) SDL_StopTextInput(app_.window());
    if (!doc_) return;
    if (auto* overlay = doc_->GetElementById("overlay")) {
        overlay->RemoveEventListener(Rml::EventId::Click, this);
        overlay->RemoveEventListener(Rml::EventId::Mousemove, this);
    }
    doc_->Close();
}

bool NetplayPanel::load() {
    const std::string file = app_.paths().assets + "ui/netplay.rml";
    doc_ = app_.ui()->LoadDocument(file);
    if (!doc_) {
        SDL_Log("[ui] document introuvable : %s", file.c_str());
        return false;
    }
    Rml::Element* list = doc_->GetElementById("list");
    for (int i = 0; list && i < list->GetNumChildren(); ++i) {
        Rml::Element* el = list->GetChild(i);
        const Rml::String name = el->GetAttribute<Rml::String>("data-row", "");
        if (name.empty()) continue;  // titre de section
        int r = -1;
        for (int k = 0; k < (int)SDL_arraysize(kRowNames); ++k)
            if (name == kRowNames[k]) r = k;
        Rml::Element* field = el->QuerySelector(".field");
        if (r < 0 || !field) {
            SDL_Log("[ui] ligne inconnue dans netplay.rml : '%s'", name.c_str());
            continue;
        }
        lines_.push_back({(Row)r, el, field, ""});
    }
    // Souris : survol = sélection, clic = valider ; clic sur le fond sombre = fermer
    // (Mousemove et pas Mouseover : voir SettingsPanel::load).
    if (auto* overlay = doc_->GetElementById("overlay")) {
        overlay->AddEventListener(Rml::EventId::Click, this);
        overlay->AddEventListener(Rml::EventId::Mousemove, this);
    }
    return lines_.size() == SDL_arraysize(kRowNames);
}

void NetplayPanel::open(const std::string& gameTitle) {
    if (!doc_ || open_) return;
    open_ = true;
    gameTitle_ = gameTitle;
    error_.clear();
    addresses_ = localAddresses();  // le PC a pu changer de réseau depuis la dernière fois
    for (const LocalAddress& a : addresses_) SDL_Log("[réseau] adresse de ce PC : %s (%s)", a.ip.c_str(), a.kind.c_str());
    if (auto* el = doc_->GetElementById("n-game")) el->SetInnerRML(escapeRml(gameTitle));
    refreshFields();
    select(selected_);
    doc_->Show();
    doc_->PullToFront();
    SDL_Log("[réseau] panneau « Jouer à deux » ouvert pour %s", gameTitle.c_str());
}

void NetplayPanel::close() {
    if (!open_) return;
    if (editing_) finishEditing(false);
    open_ = false;
    app_.sounds().play(UiSound::Back);
    doc_->Hide();
}

// ---------------------------------------------------------------------------
// Sélection et actions
// ---------------------------------------------------------------------------
void NetplayPanel::select(int index) {
    const int count = (int)lines_.size();
    if (count == 0) return;
    index = ((index % count) + count) % count;
    lines_[selected_].element->SetClass("selected", false);
    selected_ = index;
    lines_[selected_].element->SetClass("selected", true);
    refreshDescription();
}

void NetplayPanel::activate() {
    const Row r = lines_[selected_].row;
    app_.sounds().play(UiSound::Confirm);
    if (isField(r)) {
        startEditing();
        return;
    }
    NetplayRequest request;
    if (r == Row::Host) {
        request.mode = NetplayRequest::Mode::Host;  // écoute sur toutes les adresses, port par défaut
    } else {
        const std::string& address = app_.config().netplayAddress;
        if (address.empty()) {  // pas encore d'adresse : on va la saisir
            for (int i = 0; i < (int)lines_.size(); ++i)
                if (lines_[i].row == Row::Address) select(i);
            startEditing();
            return;
        }
        request.mode = NetplayRequest::Mode::Join;
        if (!parseNetplayAddress(address, request) || request.address.empty()) {
            error_ = "Adresse invalide : « " + address + " ». Exemple : 192.168.1.20 ou 192.168.1.20:55440.";
            refreshDescription();
            return;
        }
    }
    SDL_Log("[réseau] lancement : %s %s", r == Row::Host ? "hôte" : "invité", request.address.c_str());
    if (onLaunch) onLaunch(request);
}

// ---------------------------------------------------------------------------
// Saisie au clavier
// ---------------------------------------------------------------------------
void NetplayPanel::startEditing() {
    const Row r = lines_[selected_].row;
    editing_ = true;
    error_.clear();
    editBuffer_ = r == Row::Name ? app_.config().playerName : app_.config().netplayAddress;
    lines_[selected_].element->SetClass("editing", true);
    SDL_StartTextInput(app_.window());  // active les événements SDL_EVENT_TEXT_INPUT
    refreshFields();
    refreshDescription();
}

void NetplayPanel::finishEditing(bool keep) {
    if (!editing_) return;
    editing_ = false;
    SDL_StopTextInput(app_.window());
    lines_[selected_].element->SetClass("editing", false);
    if (keep) {
        // Espaces autour retirés (adresse collée depuis un message)
        const auto first = editBuffer_.find_first_not_of(' ');
        const auto last = editBuffer_.find_last_not_of(' ');
        const std::string text = first == std::string::npos ? "" : editBuffer_.substr(first, last - first + 1);
        Config& config = app_.config();
        const Row r = lines_[selected_].row;
        (r == Row::Name ? config.playerName : config.netplayAddress) = text;
        config.save(app_.paths());
        SDL_Log("[réseau] %s : '%s'", r == Row::Name ? "pseudo" : "adresse de l'hôte", text.c_str());
        app_.sounds().play(UiSound::Toggle);
        // Adresse saisie : la ligne suivante est « Rejoindre la partie »
        if (r == Row::Address && !text.empty()) select(selected_ + 1);
    } else {
        app_.sounds().play(UiSound::Back);
    }
    refreshFields();
    refreshDescription();
}

void NetplayPanel::type(const char* utf8) {
    const bool name = lines_[selected_].row == Row::Name;
    for (const char* p = utf8; *p; ++p) {
        const unsigned char c = (unsigned char)*p;
        if (c < 0x20) continue;  // caractères de contrôle (retour à la ligne collé...)
        if (name) {
            // Un caractère UTF-8 complet = son premier octet et ses octets de continuation
            const bool lead = (c & 0xC0) != 0x80;
            if (lead && utf8Length(editBuffer_) >= kMaxNameChars) break;
            editBuffer_ += (char)c;
        } else if (addressChar((char)c) && editBuffer_.size() < kMaxAddressBytes) {
            editBuffer_ += (char)c;
        }
    }
    refreshFields();
}

void NetplayPanel::erase() {
    // Retire le dernier caractère UTF-8 (octets de continuation compris)
    while (!editBuffer_.empty() && ((unsigned char)editBuffer_.back() & 0xC0) == 0x80) editBuffer_.pop_back();
    if (!editBuffer_.empty()) editBuffer_.pop_back();
    refreshFields();
}

void NetplayPanel::paste() {
    char* text = SDL_GetClipboardText();
    if (text) {
        type(text);  // filtré comme une saisie (retours à la ligne et caractères interdits retirés)
        SDL_free(text);
    }
}

void NetplayPanel::handleEditEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_TEXT_INPUT: {
        // Ctrl seul : raccourci (Ctrl+V...), pas du texte. Mais Ctrl+Alt = AltGr (@, # sur un
        // clavier français) : celui-là tape bien un caractère.
        const SDL_Keymod mod = SDL_GetModState();
        if ((mod & SDL_KMOD_CTRL) && !(mod & SDL_KMOD_ALT)) break;
        type(e.text.text);
        break;
    }
    case SDL_EVENT_KEY_DOWN:
        switch (e.key.scancode) {
        case SDL_SCANCODE_BACKSPACE: erase(); break;  // répétition acceptée : on peut maintenir
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: if (!e.key.repeat) finishEditing(true); break;
        case SDL_SCANCODE_ESCAPE: if (!e.key.repeat) finishEditing(false); break;
        case SDL_SCANCODE_V:
            if ((e.key.mod & SDL_KMOD_CTRL) && !e.key.repeat) paste();
            break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) finishEditing(true);
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) finishEditing(false);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Affichage
// ---------------------------------------------------------------------------
std::string NetplayPanel::fieldRml(Row r) const {
    const bool editingThis = editing_ && lines_[selected_].row == r;
    if (editingThis) return escapeRml(editBuffer_) + "<span class=\"caret\">|</span>";
    const Config& c = app_.config();
    switch (r) {
    case Row::Name: return c.playerName.empty() ? "" : escapeRml(c.playerName);
    case Row::Host: return addresses_.empty() ? "" : escapeRml(addresses_.front().ip);
    case Row::Address: return escapeRml(c.netplayAddress);
    case Row::Join: return "";
    }
    return "";
}

void NetplayPanel::refreshFields() {
    for (Line& line : lines_) {
        std::string rml = fieldRml(line.row);
        bool empty = false;
        if (rml.empty() && line.row == Row::Name) { rml = "automatique"; empty = true; }
        if (rml.empty() && line.row == Row::Address) { rml = "à saisir"; empty = true; }
        line.field->SetClass("empty", empty);
        if (rml == line.shown) continue;
        line.shown = rml;
        line.field->SetInnerRML(rml);
    }
}

// Explication de la ligne sélectionnée, et aides du bas.
void NetplayPanel::refreshDescription() {
    std::string desc, hints;
    const std::string game = escapeRml(gameTitle_);
    if (editing_) {
        desc = lines_[selected_].row == Row::Name
                   ? "Tape ton pseudo au clavier (10 caractères au plus)."
                   : "Tape l'adresse donnée par l'hôte, ou colle-la avec Ctrl+V. Exemple : 192.168.1.20";
        hints = key("Entrée") + "Valider " + key("Échap") + "Annuler " + key("Ctrl+V") + "Coller";
    } else {
        switch (lines_[selected_].row) {
        case Row::Name:
            desc = "Ton nom dans le jeu. Il doit être différent de celui de ton ami. Vide : « Joueur 1 » pour "
                   "l'hôte, « Joueur 2 » pour l'invité.";
            hints = key("A") + "Modifier (au clavier)";
            break;
        case Row::Host: {
            desc = "Lance " + game + " et attend ton ami. Donne-lui ton adresse : ";
            if (addresses_.empty()) desc += "<span class=\"error\">aucun réseau trouvé sur ce PC.</span>";
            for (size_t i = 0; i < addresses_.size(); ++i)
                desc += std::string(i ? ", " : "") + "<span class=\"addr\">" + escapeRml(addresses_[i].ip) +
                        "</span> (" + escapeRml(addresses_[i].kind) + ")";
            desc += ".<br/>Par Internet : utilisez Tailscale tous les deux, ou ouvre le port UDP 55440 de ta box "
                    "vers ce PC. La première fois, Windows demande d'autoriser DS Launcher : accepte.";
            hints = key("A") + "Créer la partie";
            break;
        }
        case Row::Address:
            desc = "L'adresse que t'a donnée l'hôte (exemple : 192.168.1.20). Ajoute « :port » s'il n'utilise pas "
                   "le port 55440.";
            hints = key("A") + "Modifier (au clavier)";
            break;
        case Row::Join:
            desc = error_.empty() ? "Lance " + game + " et rejoint la partie de l'hôte. Vous devez avoir le même "
                                                      "jeu, dans la même version."
                                  : "<span class=\"error\">" + escapeRml(error_) + "</span>";
            hints = key("A") + "Rejoindre";
            break;
        }
        hints += " " + key("B") + "Retour";
    }
    if (auto* el = doc_->GetElementById("s-desc")) el->SetInnerRML(desc);
    if (auto* el = doc_->GetElementById("s-hints")) el->SetInnerRML(hints);
}

// ---------------------------------------------------------------------------
// Entrées
// ---------------------------------------------------------------------------
void NetplayPanel::handleEvent(const SDL_Event& e) {
    if (editing_) {
        handleEditEvent(e);
        return;
    }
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
        // Disposition DS : A (droite) = valider ; B (bas), R (qui ouvre) ou Start = fermer
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST: activate(); break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        case SDL_GAMEPAD_BUTTON_START: close(); break;
        default: break;
        }
        break;
    default:
        break;  // souris : gérée par RmlUi (ProcessEvent)
    }
}

void NetplayPanel::update(float dt) {
    if (!open_ || editing_) return;  // pendant la saisie, les flèches ne changent pas de ligne
    int dx = 0, dy = 0;
    if (nav_.update(dt, app_.gamepad(), dx, dy) && dy) {
        app_.sounds().play(UiSound::Move);
        error_.clear();
        select(selected_ + dy);
    }
}

void NetplayPanel::ProcessEvent(Rml::Event& event) {
    if (!open_) return;
    Rml::Element* overlay = event.GetCurrentElement();
    Rml::Element* target = event.GetTargetElement();
    const bool click = event.GetId() == Rml::EventId::Click;
    if (editing_) {  // pendant la saisie : un clic ailleurs valide ce qui est tapé
        if (click) finishEditing(true);
        return;
    }
    if (click && target == overlay) {
        close();
        return;
    }
    Rml::Element* rowEl = findWithAttribute(target, overlay, "data-row");
    if (!rowEl) return;
    for (int i = 0; i < (int)lines_.size(); ++i) {
        if (lines_[i].element != rowEl) continue;
        if (i != selected_) select(i);
        if (click) activate();
        return;
    }
}
