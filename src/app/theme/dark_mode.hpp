#pragma once

#include <windows.h>

namespace tegu {

// Whether apps should show dark, as the user chose in Windows' color settings. High contrast turns
// it off, since its own colors take over.
bool system_uses_dark_mode();

// Whether the message says the color mode or the system colors may have changed
bool is_color_change(UINT msg, LPARAM lp);

// Makes the popup menus of the process dark or light, also the ones already themed. Windows has no
// documented way to theme popup menus dark, so this calls the functions of uxtheme.dll that
// Windows' own apps use, where the Windows version has them.
void set_menu_color_mode(bool dark);

// Gives a top-level window a dark or a light title bar.
void set_dark_title_bar(HWND window, bool dark);

}
