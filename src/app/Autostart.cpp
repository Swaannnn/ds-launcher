#include "app/Autostart.h"

#include <SDL3/SDL.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <string>

namespace {
const wchar_t* const kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* const kValueName = L"DS Launcher";

// Commande enregistrée : le chemin de cet exe, entre guillemets (il peut contenir des espaces).
std::wstring commandLine() {
    wchar_t exe[MAX_PATH * 4] = L"";
    const DWORD n = GetModuleFileNameW(nullptr, exe, (DWORD)(sizeof(exe) / sizeof(exe[0])));
    if (n == 0 || n >= sizeof(exe) / sizeof(exe[0])) return L"";
    return L"\"" + std::wstring(exe, n) + L"\"";
}
}  // namespace

bool Autostart::isEnabled() {
    wchar_t value[MAX_PATH * 4] = L"";
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kValueName, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
        return false;
    // Une entrée laissée par une autre copie du launcher ne compte pas comme « oui »
    return _wcsicmp(value, commandLine().c_str()) == 0;
}

bool Autostart::setEnabled(bool on) {
    LSTATUS status;
    if (on) {
        const std::wstring cmd = commandLine();
        if (cmd.empty()) return false;
        status = RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kValueName, REG_SZ, cmd.c_str(),
                                 (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        status = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kValueName);
        if (status == ERROR_FILE_NOT_FOUND) status = ERROR_SUCCESS;  // déjà absente
    }
    if (status != ERROR_SUCCESS) {
        SDL_Log("[démarrage] registre non modifié (erreur %ld)", (long)status);
        return false;
    }
    SDL_Log("[démarrage] lancement avec Windows : %s", on ? "oui" : "non");
    return true;
}

#else
bool Autostart::isEnabled() { return false; }
bool Autostart::setEnabled(bool) { return false; }
#endif
