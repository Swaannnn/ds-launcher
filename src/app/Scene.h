#pragma once
#include <SDL3/SDL.h>

class App;

// Un "écran" du launcher : bibliothèque, jeu, (bientôt) pause, réglages...
// L'App appelle, à chaque image : handleEvent (pour chaque événement) -> update -> render.
class Scene {
public:
    explicit Scene(App& app) : app_(app) {}
    virtual ~Scene() = default;

    virtual void onEnter() {}
    virtual void onExit() {}
    virtual void handleEvent(const SDL_Event&) {}
    virtual void update(float /*dt*/) {}
    virtual void render() {}  // dessiné AVANT l'interface RmlUi
    // La manette active vient d'être débranchée (le jeu se met en pause)
    virtual void onGamepadLost() {}

    // true : les événements souris/clavier sont aussi transmis à RmlUi
    virtual bool usesUi() const { return true; }
    // Images par seconde visées (le jeu impose celles de la DS, ~59,83)
    virtual double targetFps() const { return 60.0; }

protected:
    App& app_;
};
