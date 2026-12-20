#pragma once
#include <SDL3/SDL.h>

#include <string>

// Dispositions des deux écrans de la DS proposées au joueur.
// Le cœur (melonDS DS) en connaît plus (voir les logs [option] melonds_screen_layout1) :
// on garde celles qui ont un intérêt sur un écran de PC.
struct ScreenLayoutInfo {
    const char* value;        // valeur de l'option melonds_screen_layout1
    const char* name;         // nom affiché
    const char* description;  // explication (réglages, menu pause)
};

inline constexpr ScreenLayoutInfo kScreenLayouts[] = {
    {"top-bottom", "Haut et bas", "Les deux écrans l'un au-dessus de l'autre, comme sur la DS."},
    {"left-right", "Côte à côte", "Les deux écrans côte à côte : ils sont plus grands sur un écran large."},
    {"hybrid-top", "Grand écran du haut", "L'écran du haut en grand, l'écran tactile en petit à droite."},
    {"hybrid-bottom", "Grand écran tactile", "L'écran tactile (celui du bas) en grand, l'écran du haut en petit à droite."},
    {"rotate-left", "Paysage", "Les deux écrans tournés d'un quart de tour, l'écran du haut à gauche : pour les jeux "
                               "qui se tiennent comme un livre (DS tournée sur le côté)."},
};
inline constexpr int kScreenLayoutCount = (int)SDL_arraysize(kScreenLayouts);
inline constexpr const char* kDefaultScreenLayout = "top-bottom";

// Position d'une disposition dans la table (0 si la valeur est inconnue).
inline int screenLayoutIndex(const std::string& value) {
    for (int i = 0; i < kScreenLayoutCount; ++i)
        if (value == kScreenLayouts[i].value) return i;
    return 0;
}

// Valeur connue de la table, sinon la disposition par défaut (settings.json modifié à la main...).
inline std::string validScreenLayout(const std::string& value) {
    return kScreenLayouts[screenLayoutIndex(value)].value;
}

// Disposition suivante (step = +1) ou précédente (-1), en boucle.
inline std::string nextScreenLayout(const std::string& value, int step) {
    const int i = ((screenLayoutIndex(value) + step) % kScreenLayoutCount + kScreenLayoutCount) % kScreenLayoutCount;
    return kScreenLayouts[i].value;
}

inline const char* screenLayoutName(const std::string& value) { return kScreenLayouts[screenLayoutIndex(value)].name; }

// Zone de l'écran tactile dans l'image du cœur, en pixels DS. Sert à limiter le curseur
// déplacé au stick et à le placer au départ. (La souris, elle, peut aller partout : c'est
// le cœur qui décide si un appui tombe sur l'écran tactile.)
// Un écran de la DS fait 256 × 192 ; les tailles d'image ont été relevées dans les logs.
inline SDL_FRect touchAreaFor(const std::string& layout, int frameW, int frameH) {
    constexpr float kW = 256.0f, kH = 192.0f;
    const float w = (float)frameW, h = (float)frameH;
    if (layout == "top-bottom") return {0.0f, h - kH, kW, kH};      // en bas
    if (layout == "left-right") return {w - kW, 0.0f, kW, kH};      // à droite
    if (layout == "hybrid-top") return {w - kW, h - kH, kW, kH};    // petit, en bas à droite
    if (layout == "hybrid-bottom") return {0.0f, 0.0f, w - kW, h};  // le grand écran, à gauche
    if (layout == "rotate-left") return {w - kH, 0.0f, kH, kW};     // à droite, couché : 192 × 256
    return {0.0f, 0.0f, w, h};
}
