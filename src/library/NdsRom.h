#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>

// Informations lues directement dans un fichier .nds (en-tête + banner).
struct NdsInfo {
    std::string gameCode;       // ex. "ADME" (4 caractères)
    std::string internalTitle;  // titre ASCII de l'en-tête (12 caractères max)

    // Titres du banner, en UTF-8, une entrée par langue.
    // Index : 0 japonais, 1 anglais, 2 français, 3 allemand, 4 italien, 5 espagnol
    std::array<std::string, 6> titles;

    bool hasIcon = false;
    std::array<uint32_t, 32 * 32> iconRGBA{};  // pixels RGBA (octets R,G,B,A en mémoire)

    // Titre affichable : nom (+ sous-titre) dans la langue voulue, avec repli
    // sur l'anglais, puis le titre interne.
    std::string displayName(int lang = 2) const;
    // Dernière ligne du titre du banner (souvent l'éditeur), vide si absente.
    std::string publisher(int lang = 2) const;
};

namespace NdsRom {
    enum Lang { Japanese = 0, English = 1, French = 2, German = 3, Italian = 4, Spanish = 5 };

    // Lit l'en-tête et le banner. Renvoie std::nullopt si le fichier n'est pas une ROM DS lisible.
    std::optional<NdsInfo> read(const std::string& path);
}
