#include "library/NdsRom.h"

#include <fstream>
#include <vector>

#include "app/Utf8Path.h"

namespace {

uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24)); }

// UTF-16LE -> UTF-8, arrêt au premier caractère nul.
std::string utf16leToUtf8(const uint8_t* p, size_t maxChars) {
    std::string out;
    for (size_t i = 0; i < maxChars; ++i) {
        uint32_t c = rd16(p + i * 2);
        if (c == 0) break;
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < maxChars) {  // paire de substitution
            uint32_t lo = rd16(p + (i + 1) * 2);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                ++i;
            }
        }
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += char(0xE0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xF0 | (c >> 18));
            out += char(0x80 | ((c >> 12) & 0x3F));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0' || s.back() == '\r')) s.pop_back();
    size_t start = s.find_first_not_of(' ');
    return start == std::string::npos ? "" : s.substr(start);
}

std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= s.size()) {
        size_t end = s.find('\n', start);
        if (end == std::string::npos) end = s.size();
        std::string line = trim(s.substr(start, end - start));
        if (!line.empty()) lines.push_back(line);
        start = end + 1;
    }
    return lines;
}

const std::string& pickTitle(const NdsInfo& info, int lang) {
    if (lang >= 0 && lang < 6 && !info.titles[lang].empty()) return info.titles[lang];
    if (!info.titles[NdsRom::English].empty()) return info.titles[NdsRom::English];
    for (const auto& t : info.titles) if (!t.empty()) return t;
    return info.internalTitle;
}

}  // namespace

std::string NdsInfo::displayName(int lang) const {
    auto lines = splitLines(pickTitle(*this, lang));
    if (lines.empty()) return internalTitle;
    // 3 lignes = "Nom / Sous-titre / Éditeur" ; 2 lignes = "Nom / Éditeur"
    if (lines.size() >= 3) return lines[0] + " " + lines[1];
    return lines[0];
}

std::string NdsInfo::publisher(int lang) const {
    auto lines = splitLines(pickTitle(*this, lang));
    return lines.size() >= 2 ? lines.back() : "";
}

std::optional<NdsInfo> NdsRom::read(const std::string& path) {
    std::ifstream f(toPath(path), std::ios::binary);
    if (!f) return std::nullopt;

    // ---- En-tête (0x200 octets)
    uint8_t header[0x200];
    if (!f.read(reinterpret_cast<char*>(header), sizeof(header))) return std::nullopt;

    NdsInfo info;
    info.internalTitle = trim(std::string(reinterpret_cast<char*>(header), 12));
    info.gameCode = trim(std::string(reinterpret_cast<char*>(header + 0x0C), 4));
    for (char& c : info.gameCode)                       // code de jeu : caractères imprimables uniquement
        if (c < 0x20 || c > 0x7E) c = '_';
    for (char& c : info.internalTitle)
        if (c < 0x20 || c > 0x7E) c = ' ';

    // ---- Banner : icône + titres
    uint32_t bannerOffset = rd32(header + 0x68);
    if (bannerOffset == 0) return info;  // pas de banner (homebrew) : on garde l'en-tête

    // Banner version 1 = 0x840 octets (icône + 6 langues). Les versions suivantes l'étendent.
    std::vector<uint8_t> banner(0x840);
    f.seekg(bannerOffset);
    if (!f.read(reinterpret_cast<char*>(banner.data()), banner.size())) return info;

    // Titres : 6 x 128 caractères UTF-16LE à partir de 0x240
    for (int lang = 0; lang < 6; ++lang)
        info.titles[lang] = utf16leToUtf8(banner.data() + 0x240 + lang * 0x100, 128);

    // Palette : 16 couleurs BGR555 à 0x220, couleur 0 transparente
    uint32_t palette[16];
    for (int i = 0; i < 16; ++i) {
        uint16_t c = rd16(banner.data() + 0x220 + i * 2);
        uint8_t r = uint8_t((c & 0x1F) << 3), g = uint8_t(((c >> 5) & 0x1F) << 3), b = uint8_t(((c >> 10) & 0x1F) << 3);
        r = uint8_t(r | (r >> 5)); g = uint8_t(g | (g >> 5)); b = uint8_t(b | (b >> 5));  // 0x1F -> 0xFF
        uint8_t a = (i == 0) ? 0 : 255;
        // Stocké pour que les octets en mémoire soient R, G, B, A (little-endian)
        palette[i] = uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
    }

    // Icône : 32x32, 4 bits/pixel, organisée en 4x4 tuiles de 8x8 pixels, à 0x20
    const uint8_t* bitmap = banner.data() + 0x20;
    for (int ty = 0; ty < 4; ++ty)
        for (int tx = 0; tx < 4; ++tx)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    uint8_t byte = bitmap[(ty * 4 + tx) * 32 + y * 4 + x / 2];
                    uint8_t idx = (x & 1) ? (byte >> 4) : (byte & 0x0F);
                    info.iconRGBA[(ty * 8 + y) * 32 + (tx * 8 + x)] = palette[idx];
                }
    info.hasIcon = true;
    return info;
}
