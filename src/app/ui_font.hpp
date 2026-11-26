#pragma once

#include <windows.h>

namespace tegu {

// The font Windows uses for message boxes, at the DPI, for the player's windows and controls. The
// size is a percentage of the system's, and a weight of 0 keeps the system's. The caller deletes the
// font with DeleteObject.
HFONT create_message_font(UINT dpi, int size_percent = 100, LONG weight = 0);

// The font Windows uses for menus, at the DPI. The caller deletes the font with DeleteObject.
HFONT create_menu_font(UINT dpi);

// A font whose letters all have the same width, at the message font's size, for text laid out in
// columns. The caller deletes the font with DeleteObject.
HFONT create_monospace_font(UINT dpi);

}
