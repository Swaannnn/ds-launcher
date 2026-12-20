#pragma once
#include <cstdint>
#include <ctime>
#include <string>

// Petits utilitaires de texte pour l'interface RmlUi.

// Échappe le texte avant de l'insérer dans du RML (titres avec & ou <)
inline std::string escapeRml(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

// Date locale au format donné (strftime), "" si unixTime <= 0.
inline std::string formatLocalTime(int64_t unixTime, const char* format) {
    if (unixTime <= 0) return "";
    std::time_t t = (std::time_t)unixTime;
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[64];
    std::strftime(buf, sizeof(buf), format, &tm);
    return buf;
}
