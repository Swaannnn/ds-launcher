#pragma once
#include <SDL3/SDL.h>

// Direction voulue dans un menu (flèches, croix, stick gauche), avec répétition
// quand on maintient : 1er appui immédiat, puis après 0,35 s, puis toutes les 0,09 s.
// Partagé par la bibliothèque et le menu pause.
class NavRepeat {
public:
    // Renvoie true s'il faut appliquer un déplacement (dx, dy) à cette image.
    bool update(float dt, SDL_Gamepad* pad, int& dx, int& dy) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        auto btn = [&](SDL_GamepadButton b) { return pad && SDL_GetGamepadButton(pad, b); };
        const float ax = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f : 0.0f;
        const float ay = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f : 0.0f;

        dx = 0; dy = 0;
        if (keys[SDL_SCANCODE_LEFT] || btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || ax < -0.5f) dx = -1;
        if (keys[SDL_SCANCODE_RIGHT] || btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || ax > 0.5f) dx = 1;
        if (keys[SDL_SCANCODE_UP] || btn(SDL_GAMEPAD_BUTTON_DPAD_UP) || ay < -0.5f) dy = -1;
        if (keys[SDL_SCANCODE_DOWN] || btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ay > 0.5f) dy = 1;
        if (dx && dy) dx = 0;  // pas de diagonale : la verticale gagne

        if (dx != heldDx_ || dy != heldDy_) {  // nouvelle direction (ou relâchement)
            heldDx_ = dx; heldDy_ = dy;
            timer_ = 0.35f;
            return dx || dy;
        }
        if (!dx && !dy) return false;
        timer_ -= dt;
        if (timer_ > 0.0f) return false;
        timer_ = 0.09f;
        return true;
    }

private:
    int heldDx_ = 0, heldDy_ = 0;
    float timer_ = 0.0f;
};
