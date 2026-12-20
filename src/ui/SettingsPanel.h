#pragma once
#include <SDL3/SDL.h>
#include <RmlUi/Core/EventListener.h>

#include <functional>
#include <string>
#include <vector>

#include "ui/NavRepeat.h"

class App;
namespace Rml { class ElementDocument; class Element; }

// Écran « Réglages », affiché par-dessus la bibliothèque (assets/ui/settings.rml).
// Chaque changement est appliqué et enregistré dans settings.json tout de suite.
//   Haut / bas : choisir un réglage ; gauche / droite : changer sa valeur ;
//   A : valeur suivante (ou action) ; B / Échap : fermer.
class SettingsPanel : private Rml::EventListener {
public:
    explicit SettingsPanel(App& app);
    ~SettingsPanel() override;
    SettingsPanel(const SettingsPanel&) = delete;
    SettingsPanel& operator=(const SettingsPanel&) = delete;

    bool load();  // charge assets/ui/settings.rml
    void open();
    void close();
    bool isOpen() const { return open_; }

    // Appelés par la bibliothèque tant que le panneau est ouvert
    void handleEvent(const SDL_Event& e);
    void update(float dt);

    // Actions confiées à la bibliothèque :
    std::function<void()> onChooseRomFolder;  // « Dossier des ROMs » : boîte de dialogue
    std::function<void()> onRescan;           // « Actualiser la bibliothèque » : nouveau scan

private:
    // Même ordre que la table des noms (attribut data-setting) dans SettingsPanel.cpp
    enum class Setting { Volume, UiSounds, ScreenLayout, Fullscreen, Autostart, Discord, RomFolder, Covers, Rescan };
    // Lignes « action » : A déclenche quelque chose, pas de valeur à faire défiler
    static bool isAction(Setting s) {
        return s == Setting::RomFolder || s == Setting::Covers || s == Setting::Rescan;
    }

    struct Row {
        Setting setting;
        Rml::Element* element;
        Rml::Element* text = nullptr;  // valeur affichée
        std::string shown;             // dernier texte affiché (évite de refaire la mise en page)
    };

    void select(int index);
    void change(int step);  // gauche / droite sur la ligne sélectionnée
    void activate();        // A sur la ligne sélectionnée
    void apply(Setting s, int step);
    std::string valueText(Setting s) const;
    void refreshValues();   // relit la config (elle peut changer ailleurs, ex. F11)
    void refreshDescription();
    void ProcessEvent(Rml::Event& event) override;  // souris (RmlUi)

    App& app_;
    Rml::ElementDocument* doc_ = nullptr;
    std::vector<Row> rows_;
    int selected_ = 0;
    bool open_ = false;
    int volumeBeforeMute_ = 100;
    bool autostart_ = false;  // « Lancer avec Windows », relu dans le registre à l'ouverture
    NavRepeat nav_;
};
