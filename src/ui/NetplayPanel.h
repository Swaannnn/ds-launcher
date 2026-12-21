#pragma once
#include <SDL3/SDL.h>
#include <RmlUi/Core/EventListener.h>

#include <functional>
#include <string>
#include <vector>

#include "net/NetSession.h"
#include "net/NetplayRequest.h"
#include "net/PublicAddress.h"
#include "ui/NavRepeat.h"

class App;
namespace Rml { class ElementDocument; class Element; }

// Panneau « Jouer à deux », par-dessus la bibliothèque (assets/ui/netplay.rml), pour le jeu
// sélectionné. En haut le pseudo ; dessous deux cartes côte à côte :
//   « Créer la partie » (adresses de ce PC, cliquables pour les copier, et le bouton hôte) ;
//   « Rejoindre un ami » (adresse de l'hôte et le bouton invité).
// Flèches / croix : se déplacer (gauche / droite change de carte) ; A : modifier, copier ou
// lancer ; B / Échap : fermer. Le pseudo et l'adresse se tapent au clavier (Ctrl+V colle).
class NetplayPanel : private Rml::EventListener {
public:
    explicit NetplayPanel(App& app);
    ~NetplayPanel() override;
    NetplayPanel(const NetplayPanel&) = delete;
    NetplayPanel& operator=(const NetplayPanel&) = delete;

    bool load();  // charge assets/ui/netplay.rml
    // modeText : ce que permet le jeu à deux (lu dans assets/multiplayer.json)
    void open(const std::string& gameTitle, const std::string& modeText);
    void close();
    bool isOpen() const { return open_; }

    // Appelés par la bibliothèque tant que le panneau est ouvert
    void handleEvent(const SDL_Event& e);
    void update(float dt);

    // Lancer le jeu sélectionné avec cette partie à deux (confié à la bibliothèque)
    std::function<void(const NetplayRequest&)> onLaunch;

private:
    enum class Kind { Name, Address, Join, CopyIp, Host };
    // Colonne d'un élément : le pseudo est au-dessus des deux cartes
    enum Column { kTop = -1, kLeft = 0, kRight = 1 };

    struct Item {
        Kind kind;
        int column;
        Rml::Element* element;
        size_t ip = 0;  // CopyIp : indice dans addresses_
    };

    static bool isField(Kind k) { return k == Kind::Name || k == Kind::Address; }  // texte à saisir

    void buildItems();  // à chaque ouverture : les adresses du PC ont pu changer
    void refreshAddresses();  // adresse Internet arrivée : liste refaite, sélection gardée
    void select(int index);
    bool move(int dx, int dy);  // navigation à la manette / aux flèches
    void activate();            // A sur l'élément sélectionné
    void copyAddress(size_t ip);

    // --- Saisie au clavier (pseudo, adresse)
    void startEditing();
    void finishEditing(bool keep);  // keep = false : annuler
    void type(const char* utf8);
    void erase();
    void paste();
    void handleEditEvent(const SDL_Event& e);

    Rml::Element* fieldText(Kind k) const;  // <span class="input-text"> du champ
    void refreshFields();
    void refreshHints();
    void setText(const char* id, const std::string& rml);
    void ProcessEvent(Rml::Event& event) override;  // souris (RmlUi)

    App& app_;
    Rml::ElementDocument* doc_ = nullptr;
    std::vector<Item> items_;
    int selected_ = -1;
    int lastColumn_ = kLeft;  // carte où revenir en descendant depuis le pseudo
    bool open_ = false;
    std::vector<LocalAddress> local_;      // adresses des cartes réseau, relues à chaque ouverture
    PublicAddressStatus public_;           // adresse Internet (demandée à chaque ouverture)
    std::vector<LocalAddress> addresses_;  // affichées : local_ puis l'adresse Internet si connue

    bool editing_ = false;
    std::string editBuffer_;
    float caretTime_ = 0.0f;  // clignotement du curseur de saisie
    NavRepeat nav_;
};
