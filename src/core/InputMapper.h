#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "libretro.h"

// Convertit manette / clavier / souris en entrées libretro (boutons + stylet).
class InputMapper {
public:
    void setGamepad(SDL_Gamepad* pad) { pad_ = pad; }
    void setKeyboard(const bool* keys) { keys_ = keys; }

    // État d'un bouton DS vu par le jeu (false pendant un blocage, voir blockUntilReleased).
    bool joypad(unsigned id) const { return !blocked_ && rawJoypad(id); }

    // Ignore les boutons jusqu'à ce que tout soit relâché. Évite qu'un bouton qui sert
    // à fermer le menu pause (A, Entrée...) soit aussi reçu par le jeu.
    void blockUntilReleased() { blocked_ = true; }
    void updateBlock() {
        if (!blocked_) return;
        for (unsigned id = 0; id <= RETRO_DEVICE_ID_JOYPAD_R3; ++id)
            if (rawJoypad(id)) return;
        blocked_ = false;
    }

private:
    // Mapping positionnel façon Nintendo : A = bouton droit, B = bouton bas...
    bool rawJoypad(unsigned id) const {
        auto pb = [&](SDL_GamepadButton b) { return pad_ && SDL_GetGamepadButton(pad_, b); };
        auto kb = [&](SDL_Scancode s) { return keys_ && keys_[s]; };
        switch (id) {
        case RETRO_DEVICE_ID_JOYPAD_A:      return pb(SDL_GAMEPAD_BUTTON_EAST)  || kb(SDL_SCANCODE_X);
        case RETRO_DEVICE_ID_JOYPAD_B:      return pb(SDL_GAMEPAD_BUTTON_SOUTH) || kb(SDL_SCANCODE_Z);
        case RETRO_DEVICE_ID_JOYPAD_X:      return pb(SDL_GAMEPAD_BUTTON_NORTH) || kb(SDL_SCANCODE_S);
        case RETRO_DEVICE_ID_JOYPAD_Y:      return pb(SDL_GAMEPAD_BUTTON_WEST)  || kb(SDL_SCANCODE_A);
        case RETRO_DEVICE_ID_JOYPAD_L:      return pb(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)  || kb(SDL_SCANCODE_Q);
        case RETRO_DEVICE_ID_JOYPAD_R:      return pb(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) || kb(SDL_SCANCODE_W);
        case RETRO_DEVICE_ID_JOYPAD_START:  return pb(SDL_GAMEPAD_BUTTON_START) || kb(SDL_SCANCODE_RETURN);
        case RETRO_DEVICE_ID_JOYPAD_SELECT: return pb(SDL_GAMEPAD_BUTTON_BACK)  || kb(SDL_SCANCODE_RSHIFT);
        // Croix : croix de la manette, stick gauche ou flèches du clavier
        case RETRO_DEVICE_ID_JOYPAD_UP:     return pb(SDL_GAMEPAD_BUTTON_DPAD_UP)    || stick(SDL_GAMEPAD_AXIS_LEFTY, -1) || kb(SDL_SCANCODE_UP);
        case RETRO_DEVICE_ID_JOYPAD_DOWN:   return pb(SDL_GAMEPAD_BUTTON_DPAD_DOWN)  || stick(SDL_GAMEPAD_AXIS_LEFTY, +1) || kb(SDL_SCANCODE_DOWN);
        case RETRO_DEVICE_ID_JOYPAD_LEFT:   return pb(SDL_GAMEPAD_BUTTON_DPAD_LEFT)  || stick(SDL_GAMEPAD_AXIS_LEFTX, -1) || kb(SDL_SCANCODE_LEFT);
        case RETRO_DEVICE_ID_JOYPAD_RIGHT:  return pb(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || stick(SDL_GAMEPAD_AXIS_LEFTX, +1) || kb(SDL_SCANCODE_RIGHT);
        default: return false;
        }
    }

    // Stick gauche vu comme une croix : la direction est appuyée quand le stick est
    // poussé à plus de la moitié dans ce sens. En diagonale (45°), chaque axe vaut ~70 % :
    // les deux directions sont appuyées, comme sur la croix.
    bool stick(SDL_GamepadAxis axis, int sign) const {
        if (!pad_) return false;
        return sign * SDL_GetGamepadAxis(pad_, axis) > kStickThreshold;
    }


    // =======================================================================
    // Stylet (écran tactile) : souris, ou stick droit + R2
    // =======================================================================
public:
    // Appui du stylet : clic gauche de la souris ou gâchette droite (R2).
    bool stylusPressed() const {
        return mouseDown_ || (pad_ && SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerThreshold);
    }

    // Zone de l'écran tactile dans l'image du cœur (pixels DS), donnée par la scène de jeu
    // selon la disposition des écrans (voir touchAreaFor). Quand elle change (début du jeu,
    // autre disposition), le curseur est replacé en son centre.
    void setTouchArea(const SDL_FRect& area) {
        if (area.x == area_.x && area.y == area_.y && area.w == area_.w && area.h == area_.h) return;
        area_ = area;
        cursorX_ = area.x + area.w / 2.0f;
        cursorY_ = area.y + area.h / 2.0f;
    }

    // Stick droit -> déplacement du curseur, limité à l'écran tactile.
    //  - zone morte, puis courbe quadratique : précis au début de la course, rapide à fond ;
    //  - gâchette gauche (L2) maintenue : mode précision, vitesse divisée par 3.
    void updateStick(float dt) {
        if (!pad_ || area_.w <= 0) return;
        const float ax = SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f;
        const float ay = SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
        const float mag = std::sqrt(ax * ax + ay * ay);
        if (stylusPressed()) lastMoveNs_ = SDL_GetTicksNS();  // un appui fait réapparaître le curseur
        if (mag < kDeadzone) return;

        const float t = std::min(1.0f, (mag - kDeadzone) / (1.0f - kDeadzone));
        const bool precise = SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerThreshold;
        const float v = t * t * kSpeed * (precise ? kPreciseFactor : 1.0f) * dt;
        // Si le curseur était hors de l'écran tactile (souris), il y revient d'abord
        cursorX_ = std::clamp(cursorX_ + ax / mag * v, area_.x, area_.x + area_.w - 1);
        cursorY_ = std::clamp(cursorY_ + ay / mag * v, area_.y, area_.y + area_.h - 1);
        lastMoveNs_ = SDL_GetTicksNS();
    }

    // Événements souris (coordonnées fenêtre) -> position dans l'image du cœur.
    // La souris n'est pas limitée à l'écran tactile : elle suit la main.
    void onMouseEvent(SDL_Renderer* r, const SDL_FRect& dst, const SDL_Event& e, int frameW, int frameH) {
        float wx = 0, wy = 0;
        if (e.type == SDL_EVENT_MOUSE_MOTION) { wx = e.motion.x; wy = e.motion.y; }
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            if (e.button.button != SDL_BUTTON_LEFT) return;
            wx = e.button.x; wy = e.button.y;
            mouseDown_ = (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        } else return;

        float rx = 0, ry = 0;
        SDL_RenderCoordinatesFromWindow(r, wx, wy, &rx, &ry);
        if (dst.w <= 0 || !frameW) return;
        cursorX_ = std::clamp((rx - dst.x) / dst.w * frameW, 0.0f, (float)frameW - 1);
        cursorY_ = std::clamp((ry - dst.y) / dst.h * frameH, 0.0f, (float)frameH - 1);
        lastMoveNs_ = SDL_GetTicksNS();
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
            SDL_Log("[stylet] appui souris en %.0f, %.0f (pixels DS ; fenêtre %.0f, %.0f)", cursorX_, cursorY_, wx, wy);
    }

    // Relâche le stylet souris (ex. : ouverture du menu pause pendant un appui).
    void releaseMouse() { mouseDown_ = false; }

    // libretro attend -0x7fff..+0x7fff sur toute l'image affichée
    int16_t pointer(unsigned id, int frameW, int frameH) const {
        if (!frameW || !frameH) return 0;
        switch (id) {
        case RETRO_DEVICE_ID_POINTER_X:       return (int16_t)std::lround((cursorX_ / frameW * 2.0f - 1.0f) * 0x7fff);
        case RETRO_DEVICE_ID_POINTER_Y:       return (int16_t)std::lround((cursorY_ / frameH * 2.0f - 1.0f) * 0x7fff);
        // Pas d'appui pendant un blocage (fermeture du menu pause, aperçu d'une disposition)
        case RETRO_DEVICE_ID_POINTER_PRESSED: return !blocked_ && stylusPressed() ? 1 : 0;
        default: return 0;
        }
    }

    // Curseur dessiné par-dessus l'image : un anneau blanc bordé de sombre (lisible sur
    // fond clair comme sur fond foncé) avec un point au centre, la pointe du stylet.
    // Pendant un appui : anneau et disque rouges. Disparaît 3 s après le dernier mouvement.
    void drawCursor(SDL_Renderer* r, const SDL_FRect& dst, int frameW) const {
        const bool pressed = stylusPressed();
        if (!frameW || (!pressed && SDL_GetTicksNS() - lastMoveNs_ > kCursorTimeoutNs)) return;
        const float s = dst.w / frameW;  // taille d'un pixel DS à l'écran
        const float cx = dst.x + (cursorX_ + 0.5f) * s, cy = dst.y + (cursorY_ + 0.5f) * s;
        const float radius = std::max(9.0f, 4.5f * s);
        const float width = std::max(2.0f, 0.5f * s);

        SDL_BlendMode previous = SDL_BLENDMODE_NONE;
        SDL_GetRenderDrawBlendMode(r, &previous);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        const SDL_FColor shadow{0.0f, 0.0f, 0.0f, 0.55f};
        const SDL_FColor ring = pressed ? SDL_FColor{1.0f, 0.35f, 0.37f, 1.0f} : SDL_FColor{1.0f, 1.0f, 1.0f, 0.95f};
        if (pressed) drawRing(r, cx, cy, 0.0f, radius, SDL_FColor{1.0f, 0.35f, 0.37f, 0.35f});  // disque plein
        drawRing(r, cx, cy, radius - width - 1.5f, radius + 1.5f, shadow);                     // bord sombre
        drawRing(r, cx, cy, radius - width, radius, ring);                                     // anneau
        drawRing(r, cx, cy, 0.0f, width + 1.5f, shadow);                                       // point central
        drawRing(r, cx, cy, 0.0f, width, ring);
        SDL_SetRenderDrawBlendMode(r, previous);
    }

private:
    // Anneau (ou disque si inner = 0) dessiné en triangles avec SDL_RenderGeometry.
    static void drawRing(SDL_Renderer* r, float cx, float cy, float inner, float outer, SDL_FColor color) {
        constexpr int kSegments = 32;
        SDL_Vertex v[2 * (kSegments + 1)];
        int idx[6 * kSegments];
        for (int i = 0; i <= kSegments; ++i) {
            const float a = i * 2.0f * 3.14159265f / kSegments;
            const float c = std::cos(a), sn = std::sin(a);
            v[2 * i]     = {{cx + c * inner, cy + sn * inner}, color, {0.0f, 0.0f}};
            v[2 * i + 1] = {{cx + c * outer, cy + sn * outer}, color, {0.0f, 0.0f}};
        }
        for (int i = 0; i < kSegments; ++i) {
            const int a = 2 * i, b = 2 * i + 1, c = 2 * i + 2, d = 2 * i + 3;
            int* t = idx + 6 * i;
            t[0] = a; t[1] = b; t[2] = c;
            t[3] = b; t[4] = d; t[5] = c;
        }
        SDL_RenderGeometry(r, nullptr, v, 2 * (kSegments + 1), idx, 6 * kSegments);
    }

    static constexpr float kDeadzone = 0.15f;
    static constexpr float kSpeed = 260.0f;              // pixels DS / seconde, stick à fond
    static constexpr float kPreciseFactor = 1.0f / 3.0f;  // mode précision (L2)
    static constexpr int kStickThreshold = 16384;        // moitié de la course du stick gauche (32767)
    static constexpr int kTriggerThreshold = 16000;      // gâchette enfoncée à environ la moitié
    static constexpr Uint64 kCursorTimeoutNs = 3'000'000'000ULL;

    SDL_Gamepad* pad_ = nullptr;
    const bool* keys_ = nullptr;
    float cursorX_ = 0, cursorY_ = 0;
    SDL_FRect area_{};  // écran tactile (vide tant que la première image n'est pas arrivée)
    bool mouseDown_ = false;
    bool blocked_ = false;
    Uint64 lastMoveNs_ = 0;
};
