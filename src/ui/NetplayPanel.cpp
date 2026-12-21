#include "ui/NetplayPanel.h"

#include <RmlUi/Core.h>

#include "app/App.h"
#include "app/UiSounds.h"
#include "ui/UiText.h"

namespace {
constexpr size_t kMaxNameChars = 10;     // le pseudo d'une DS fait 10 caractères au plus
constexpr size_t kMaxAddressBytes = 64;  // nom d'hôte ou adresse IP, avec « :port »
constexpr float kCaretPeriod = 0.53f;    // demi-période du clignotement du curseur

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

std::string trimSpaces(const std::string& s) {
    const auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(' ') - first + 1);
}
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
    // Souris : survol = sélection, clic = valider ; clic sur le fond sombre = fermer
    // (Mousemove et pas Mouseover : voir SettingsPanel::load).
    if (auto* overlay = doc_->GetElementById("overlay")) {
        overlay->AddEventListener(Rml::EventId::Click, this);
        overlay->AddEventListener(Rml::EventId::Mousemove, this);
    }
    for (const char* name : {"name", "host", "address", "join"}) {
        const std::string selector = std::string("[data-item=") + name + "]";
        if (!doc_->QuerySelector(selector)) {
            SDL_Log("[ui] netplay.rml : élément data-item=\"%s\" manquant", name);
            return false;
        }
    }
    return true;
}

// Liste des éléments sélectionnables, dans l'ordre : pseudo, carte de gauche (adresses du PC
// puis « Créer la partie »), carte de droite (adresse de l'hôte puis « Rejoindre »).
void NetplayPanel::buildItems() {
    items_.clear();
    selected_ = -1;
    auto item = [&](const char* name) { return doc_->QuerySelector(std::string("[data-item=") + name + "]"); };

    // Les adresses de ce PC : une ligne cliquable chacune (A ou clic = copier)
    std::string rml;
    for (size_t i = 0; i < addresses_.size(); ++i)
        rml += "<div class=\"addr\" data-item=\"ip\"><div class=\"ip\">" + escapeRml(addresses_[i].ip) +
               "</div><div class=\"kind\">" + escapeRml(addresses_[i].kind) + "</div><div class=\"copy\">Copier</div></div>";
    if (local_.empty()) rml = "<div class=\"none\">Aucun réseau trouvé sur ce PC.</div>" + rml;
    // Adresse Internet pas encore connue : ligne d'attente (pas sélectionnable)
    if (public_.ip.empty() && public_.pending)
        rml += "<div class=\"addr wait\"><div class=\"ip\">Adresse Internet…</div><div class=\"kind\">recherche</div></div>";
    else if (public_.ip.empty() && public_.failed)
        rml += "<div class=\"addr wait\"><div class=\"ip\">Adresse Internet</div><div class=\"kind\">introuvable</div></div>";
    Rml::Element* list = doc_->GetElementById("n-addresses");
    if (list) list->SetInnerRML(rml);

    items_.push_back({Kind::Name, kTop, item("name")});
    size_t ip = 0;
    for (int i = 0; list && i < list->GetNumChildren(); ++i) {
        Rml::Element* el = list->GetChild(i);
        if (el->HasAttribute("data-item")) items_.push_back({Kind::CopyIp, kLeft, el, ip++});
    }
    items_.push_back({Kind::Host, kLeft, item("host")});
    items_.push_back({Kind::Address, kRight, item("address")});
    items_.push_back({Kind::Join, kRight, item("join")});
}

// Adresses affichées = celles des cartes réseau, plus l'adresse Internet (si elle est connue et
// différente). Refait la liste sans perdre l'élément sélectionné.
void NetplayPanel::refreshAddresses() {
    public_ = publicAddress();
    addresses_ = local_;
    bool known = false;
    for (const LocalAddress& a : local_) known = known || a.ip == public_.ip;
    if (!public_.ip.empty() && !known) addresses_.push_back({public_.ip, "Internet"});

    const bool had = selected_ >= 0;
    const Kind kind = had ? items_[selected_].kind : Kind::Host;
    const size_t ip = had ? items_[selected_].ip : 0;
    buildItems();
    if (!had) return;
    int target = -1;
    for (int i = 0; i < (int)items_.size(); ++i) {
        if (items_[i].kind != kind) continue;
        if (kind != Kind::CopyIp || items_[i].ip == ip) target = i;
    }
    if (target < 0)
        for (int i = 0; i < (int)items_.size(); ++i)
            if (items_[i].kind == Kind::Host) target = i;
    select(target);
}

void NetplayPanel::open(const std::string& gameTitle, const std::string& modeText) {
    if (!doc_ || open_) return;
    open_ = true;
    local_ = localAddresses();  // le PC a pu changer de réseau depuis la dernière fois
    for (const LocalAddress& a : local_) SDL_Log("[réseau] adresse de ce PC : %s (%s)", a.ip.c_str(), a.kind.c_str());
    requestPublicAddress();  // réponse plus tard, vue dans update()
    selected_ = -1;
    for (Item& it : items_) it.element->SetClass("selected", false);
    refreshAddresses();
    setText("n-game", escapeRml(gameTitle));
    setText("n-mode", modeText.empty() ? "" : "Mode à deux : " + escapeRml(modeText));
    setText("n-copied", "");
    setText("n-error", "");
    refreshFields();
    // Point de départ : « Rejoindre » si une adresse est déjà connue, sinon « Créer la partie »
    const Kind start = app_.config().netplayAddress.empty() ? Kind::Host : Kind::Join;
    for (int i = 0; i < (int)items_.size(); ++i)
        if (items_[i].kind == start) select(i);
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
// Sélection et navigation
// ---------------------------------------------------------------------------
void NetplayPanel::select(int index) {
    if (index < 0 || index >= (int)items_.size()) return;
    if (selected_ >= 0) items_[selected_].element->SetClass("selected", false);
    selected_ = index;
    items_[selected_].element->SetClass("selected", true);
    if (items_[selected_].column != kTop) lastColumn_ = items_[selected_].column;
    refreshHints();
}

// Haut / bas : dans la carte (au-dessus de la première ligne : le pseudo).
// Gauche / droite : l'autre carte (bouton vers bouton, sinon première ligne).
// Renvoie false si on ne bouge pas (bord du panneau).
bool NetplayPanel::move(int dx, int dy) {
    if (selected_ < 0) return false;
    const Item& cur = items_[selected_];
    auto firstOf = [&](int column) {
        for (int i = 0; i < (int)items_.size(); ++i)
            if (items_[i].column == column) return i;
        return -1;
    };
    auto buttonOf = [&](int column) {
        for (int i = 0; i < (int)items_.size(); ++i)
            if (items_[i].column == column && (items_[i].kind == Kind::Host || items_[i].kind == Kind::Join)) return i;
        return -1;
    };
    int target = -1;
    if (cur.column == kTop) {
        if (dy > 0) target = firstOf(lastColumn_);
        else if (dx) target = firstOf(dx < 0 ? kLeft : kRight);
    } else if (dx) {
        const int other = dx < 0 ? kLeft : kRight;
        if (other == cur.column) return false;
        const bool onButton = cur.kind == Kind::Host || cur.kind == Kind::Join;
        target = onButton ? buttonOf(other) : firstOf(other);
    } else if (dy < 0) {
        // Ligne précédente de la même carte, ou le pseudo
        target = 0;
        for (int i = selected_ - 1; i > 0; --i)
            if (items_[i].column == cur.column) { target = i; break; }
    } else if (dy > 0) {
        for (int i = selected_ + 1; i < (int)items_.size(); ++i)
            if (items_[i].column == cur.column) { target = i; break; }
    }
    if (target < 0 || target == selected_) return false;
    select(target);
    return true;
}

void NetplayPanel::activate() {
    const Item& cur = items_[selected_];
    app_.sounds().play(UiSound::Confirm);
    if (isField(cur.kind)) {
        startEditing();
        return;
    }
    if (cur.kind == Kind::CopyIp) {
        copyAddress(cur.ip);
        return;
    }
    NetplayRequest request;
    if (cur.kind == Kind::Host) {
        request.mode = NetplayRequest::Mode::Host;  // écoute sur toutes les adresses, port par défaut
    } else {
        const std::string& address = app_.config().netplayAddress;
        if (address.empty()) {  // pas encore d'adresse : on va la saisir
            for (int i = 0; i < (int)items_.size(); ++i)
                if (items_[i].kind == Kind::Address) select(i);
            startEditing();
            return;
        }
        request.mode = NetplayRequest::Mode::Join;
        if (!parseNetplayAddress(address, request) || request.address.empty()) {
            setText("n-error", "Adresse invalide. Exemple : 192.168.1.20 ou 192.168.1.20:55440");
            return;
        }
    }
    SDL_Log("[réseau] lancement : %s %s", cur.kind == Kind::Host ? "hôte" : "invité", request.address.c_str());
    if (onLaunch) onLaunch(request);
}

// Copie une adresse de ce PC dans le presse-papiers, à coller dans un message à l'ami.
void NetplayPanel::copyAddress(size_t ip) {
    if (ip >= addresses_.size()) return;
    const std::string& text = addresses_[ip].ip;
    if (SDL_SetClipboardText(text.c_str())) {
        setText("n-copied", "Copiée ! Colle-la dans un message à ton ami.");
        SDL_Log("[réseau] adresse copiée : %s", text.c_str());
    } else {
        setText("n-copied", "Copie impossible : donne-lui l'adresse à la main.");
        SDL_Log("[réseau] copie impossible : %s", SDL_GetError());
    }
}

// ---------------------------------------------------------------------------
// Saisie au clavier
// ---------------------------------------------------------------------------
void NetplayPanel::startEditing() {
    const Kind k = items_[selected_].kind;
    editing_ = true;
    caretTime_ = 0.0f;
    setText("n-error", "");
    editBuffer_ = k == Kind::Name ? app_.config().playerName : app_.config().netplayAddress;
    items_[selected_].element->SetClass("editing", true);
    SDL_StartTextInput(app_.window());  // active les événements SDL_EVENT_TEXT_INPUT
    refreshFields();
    refreshHints();
}

void NetplayPanel::finishEditing(bool keep) {
    if (!editing_) return;
    editing_ = false;
    SDL_StopTextInput(app_.window());
    const Kind k = items_[selected_].kind;
    items_[selected_].element->SetClass("editing", false);
    if (keep) {
        const std::string text = trimSpaces(editBuffer_);  // adresse collée depuis un message
        Config& config = app_.config();
        (k == Kind::Name ? config.playerName : config.netplayAddress) = text;
        config.save(app_.paths());
        SDL_Log("[réseau] %s : '%s'", k == Kind::Name ? "pseudo" : "adresse de l'hôte", text.c_str());
        app_.sounds().play(UiSound::Toggle);
        refreshFields();
        // Adresse saisie : on passe au bouton « Rejoindre », juste en dessous
        if (k == Kind::Address && !text.empty()) move(0, 1);
    } else {
        app_.sounds().play(UiSound::Back);
        refreshFields();
    }
    refreshHints();
}

void NetplayPanel::type(const char* utf8) {
    const bool name = items_[selected_].kind == Kind::Name;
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
    caretTime_ = 0.0f;  // curseur visible pendant qu'on tape
    refreshFields();
}

void NetplayPanel::erase() {
    // Retire le dernier caractère UTF-8 (octets de continuation compris)
    while (!editBuffer_.empty() && ((unsigned char)editBuffer_.back() & 0xC0) == 0x80) editBuffer_.pop_back();
    if (!editBuffer_.empty()) editBuffer_.pop_back();
    caretTime_ = 0.0f;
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
Rml::Element* NetplayPanel::fieldText(Kind k) const {
    for (const Item& it : items_)
        if (it.kind == k) return it.element->QuerySelector(".input-text");
    return nullptr;
}

// Texte des deux champs : la saisie en cours avec son curseur, sinon la valeur enregistrée,
// sinon un texte d'exemple grisé.
void NetplayPanel::refreshFields() {
    const Config& c = app_.config();
    const bool editingName = editing_ && items_[selected_].kind == Kind::Name;
    const bool editingAddress = editing_ && items_[selected_].kind == Kind::Address;
    struct Field {
        Kind kind;
        bool editing;
        const std::string& value;
        const char* placeholder;
    };
    const Field fields[] = {
        {Kind::Name, editingName, c.playerName, "Joueur 1 ou Joueur 2"},
        {Kind::Address, editingAddress, c.netplayAddress, "exemple : 192.168.1.20"},
    };
    for (const Field& f : fields) {
        Rml::Element* el = fieldText(f.kind);
        if (!el) continue;
        std::string rml;
        bool placeholder = false;
        if (f.editing) {
            rml = escapeRml(editBuffer_) + "<span class=\"caret\"></span>";
        } else if (f.value.empty()) {
            rml = f.placeholder;
            placeholder = true;
        } else {
            rml = escapeRml(f.value);
        }
        el->SetClass("placeholder", placeholder);
        el->SetInnerRML(rml);
    }
}

// Aides du bas, selon l'élément sélectionné.
void NetplayPanel::refreshHints() {
    std::string hints;
    if (editing_) {
        hints = key("Entrée") + "Valider" + key("Échap") + "Annuler" + key("Ctrl+V") + "Coller";
    } else if (selected_ >= 0) {
        switch (items_[selected_].kind) {
        case Kind::Name: hints = key("A") + "Modifier le pseudo (clavier)"; break;
        case Kind::Address: hints = key("A") + "Saisir l'adresse (clavier)"; break;
        case Kind::CopyIp: hints = key("A") + "Copier l'adresse"; break;
        case Kind::Host: hints = key("A") + "Créer la partie"; break;
        case Kind::Join: hints = key("A") + "Rejoindre"; break;
        }
        hints += key("B") + "Fermer";
    }
    setText("n-hints", hints);
}

void NetplayPanel::setText(const char* id, const std::string& rml) {
    if (auto* el = doc_->GetElementById(id)) el->SetInnerRML(rml);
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
    if (!open_) return;
    // Réponse de la recherche de l'adresse Internet (fil séparé) : liste des adresses refaite
    const PublicAddressStatus status = publicAddress();
    if (status.ip != public_.ip || status.pending != public_.pending || status.failed != public_.failed)
        refreshAddresses();
    if (editing_) {  // pendant la saisie, les flèches ne bougent pas : le curseur clignote
        caretTime_ += dt;
        const bool on = SDL_fmodf(caretTime_, 2.0f * kCaretPeriod) < kCaretPeriod;
        if (Rml::Element* text = fieldText(items_[selected_].kind))
            if (Rml::Element* caret = text->QuerySelector(".caret")) caret->SetClass("off", !on);
        return;
    }
    int dx = 0, dy = 0;
    if (nav_.update(dt, app_.gamepad(), dx, dy) && move(dx, dy)) app_.sounds().play(UiSound::Move);
}

void NetplayPanel::ProcessEvent(Rml::Event& event) {
    if (!open_) return;
    Rml::Element* overlay = event.GetCurrentElement();
    Rml::Element* target = event.GetTargetElement();
    const bool click = event.GetId() == Rml::EventId::Click;
    if (editing_) {  // pendant la saisie : un clic ailleurs valide ce qui est tapé
        if (click) finishEditing(true);
        if (!click) return;
    }
    if (click && target == overlay) {
        close();
        return;
    }
    Rml::Element* itemEl = findWithAttribute(target, overlay, "data-item");
    if (!itemEl) return;
    for (int i = 0; i < (int)items_.size(); ++i) {
        if (items_[i].element != itemEl) continue;
        if (i != selected_) select(i);
        if (click) activate();
        return;
    }
}
