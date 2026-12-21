#pragma once
#include <RmlUi/Core/EventListener.h>

#include <memory>
#include <string>
#include <vector>

#include "app/Scene.h"
#include "library/MultiplayerGames.h"
#include "ui/NavRepeat.h"

class SettingsPanel;
class NetplayPanel;
struct GameEntry;
namespace Rml { class ElementDocument; class Element; }

// Grille des jeux, navigable à la manette, au clavier et à la souris.
// Boutons : disposition DS (A = bouton de droite = jouer, Y = gauche = favori,
// X = haut = réglages, Select = changer le tri). Clavier : Entrée, F, T, Échap.
// Le dossier des ROMs et l'actualisation se trouvent dans les réglages (SettingsPanel).
class LibraryScene : public Scene, private Rml::EventListener {
public:
    explicit LibraryScene(App& app);
    ~LibraryScene() override;

    bool load();  // charge assets/ui/library.rml
    // Message temporaire en bas à droite ; error = true : présenté comme une erreur (rouge)
    void showMessage(const std::string& text, float seconds = 5.0f, bool error = false);

    void onEnter() override;
    void onExit() override;
    void handleEvent(const SDL_Event& e) override;
    void update(float dt) override;

private:
    void rebuild();          // recrée les cartes à partir de la bibliothèque
    void sortOrder();        // calcule order_ : favoris d'abord, puis selon le tri choisi
    GameEntry& game(int position);  // jeu affiché à cette position de la grille
    std::string coverFile(const GameEntry& g) const;  // "A2DP.png" si covers/A2DP.png existe, sinon ""
    void toggleFavorite();   // jeu sélectionné
    void cycleSort();        // A-Z -> Récents -> Plus joués -> A-Z
    void select(int index);  // change la sélection et met à jour le panneau du bas
    void updatePreview(int index);  // aperçu de la sauvegarde (-1 = aucun jeu)
    void move(int dx, int dy);
    int columns();           // nombre de cartes par ligne (dépend de la largeur de la fenêtre)
    void launchSelected();
    void rescan();
    void chooseRomDirectory();                         // ouvre la boîte « Choisir un dossier »
    void pollFolderDialog();                           // récupère son résultat (appelé dans update)
    void applyRomDirectory(const std::string& dir);   // enregistre le dossier et rescanne
    void openSettings();
    void openNetplay();       // panneau « Jouer à deux » pour le jeu sélectionné
    bool panelOpen() const;   // Réglages ou « Jouer à deux » ouvert : la grille ne répond plus
    void ProcessEvent(Rml::Event& event) override;  // clics souris (RmlUi)

    Rml::ElementDocument* doc_ = nullptr;
    Rml::Element* grid_ = nullptr;
    Rml::Element* settingsButton_ = nullptr;
    Rml::Element* sortButton_ = nullptr;
    Rml::Element* duoButton_ = nullptr;
    std::vector<int> order_;  // position dans la grille -> indice dans library().games()
    std::unique_ptr<SettingsPanel> settings_;  // écran Réglages, par-dessus la grille
    std::unique_ptr<NetplayPanel> netplay_;    // panneau « Jouer à deux », par-dessus la grille
    MultiplayerGames duoGames_;                // jeux qui ont un mode à deux (assets/multiplayer.json)
    bool dialogOpen_ = false;    // la boîte de dialogue est ouverte : on ignore les entrées
    std::string dialogStart_;    // dossier de départ (doit vivre tant que la boîte est ouverte)
    int selected_ = 0;
    int gameCount_ = 0;
    std::string selectedPath_;  // pour retrouver la sélection après un rescan

    NavRepeat nav_;  // directions maintenues (stick, croix, flèches)
    float messageTimer_ = 0.0f;
};
