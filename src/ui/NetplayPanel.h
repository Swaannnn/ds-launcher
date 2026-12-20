#pragma once
#include <SDL3/SDL.h>
#include <RmlUi/Core/EventListener.h>

#include <functional>
#include <string>
#include <vector>

#include "net/NetSession.h"
#include "net/NetplayRequest.h"
#include "ui/NavRepeat.h"

class App;
namespace Rml { class ElementDocument; class Element; }

// Panneau « Jouer à deux », par-dessus la bibliothèque (assets/ui/netplay.rml), pour le jeu
// sélectionné : pseudo, créer la partie (hôte), adresse de l'hôte et rejoindre (invité).
//   Haut / bas : choisir une ligne ; A : modifier ou lancer ; B / Échap : fermer.
// Le pseudo et l'adresse se tapent au clavier (Ctrl+V colle une adresse reçue par message).
class NetplayPanel : private Rml::EventListener {
public:
    explicit NetplayPanel(App& app);
    ~NetplayPanel() override;
    NetplayPanel(const NetplayPanel&) = delete;
    NetplayPanel& operator=(const NetplayPanel&) = delete;

    bool load();  // charge assets/ui/netplay.rml
    void open(const std::string& gameTitle);
    void close();
    bool isOpen() const { return open_; }

    // Appelés par la bibliothèque tant que le panneau est ouvert
    void handleEvent(const SDL_Event& e);
    void update(float dt);

    // Lancer le jeu sélectionné avec cette partie à deux (confié à la bibliothèque)
    std::function<void(const NetplayRequest&)> onLaunch;

private:
    // Même ordre que la table des noms (attribut data-row) dans NetplayPanel.cpp
    enum class Row { Name, Host, Address, Join };
    static bool isField(Row r) { return r == Row::Name || r == Row::Address; }  // texte à saisir

    struct Line {
        Row row;
        Rml::Element* element;
        Rml::Element* field;  // valeur affichée
        std::string shown;    // dernier RML affiché (évite de refaire la mise en page)
    };

    void select(int index);
    void activate();  // A sur la ligne sélectionnée

    // --- Saisie au clavier (pseudo, adresse)
    void startEditing();
    void finishEditing(bool keep);  // keep = false : annuler
    void type(const char* utf8);
    void erase();
    void paste();
    void handleEditEvent(const SDL_Event& e);

    std::string fieldRml(Row r) const;  // valeur affichée (RML)
    void refreshFields();
    void refreshDescription();
    void ProcessEvent(Rml::Event& event) override;  // souris (RmlUi)

    App& app_;
    Rml::ElementDocument* doc_ = nullptr;
    std::vector<Line> lines_;
    int selected_ = 0;
    bool open_ = false;
    std::string gameTitle_;
    std::vector<LocalAddress> addresses_;  // relues à chaque ouverture

    bool editing_ = false;
    std::string editBuffer_;
    std::string error_;  // message d'erreur sous la ligne « Rejoindre » (adresse invalide...)
    NavRepeat nav_;
};
