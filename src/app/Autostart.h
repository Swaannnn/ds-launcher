#pragma once

// « Lancer avec Windows » : une entrée au nom de DS Launcher dans la clé
// HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run, qui contient le
// chemin de l'exe. Windows lance tout ce qui s'y trouve à l'ouverture de la session.
// (Sur un autre système : fonctions sans effet.)
namespace Autostart {
// Vrai si l'entrée existe et désigne bien cet exe-ci.
bool isEnabled();
// Crée ou supprime l'entrée. Renvoie false en cas d'échec (le détail est dans le journal).
bool setEnabled(bool on);
}  // namespace Autostart
