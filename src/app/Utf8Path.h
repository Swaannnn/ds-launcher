#pragma once
#include <filesystem>
#include <string>

// Tout le launcher manipule des chemins en UTF-8 (std::string).
// Ces deux fonctions font la conversion avec std::filesystem, y compris sous
// Windows (accents dans les noms de dossiers ou de ROMs).
inline std::filesystem::path toPath(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

inline std::string fromPath(const std::filesystem::path& p) {
    std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
