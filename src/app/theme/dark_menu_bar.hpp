#pragma once

#include "app/theme/palette.hpp"

#include <windows.h>

namespace tegu {

// Draws a window's menu bar in the palette's colors. Windows draws menu bars only light, so with a
// dark palette this answers the messages Windows sends a window to let it draw its own menu bar,
// which it doesn't document, and covers the light line Windows draws under the bar. Returns true and
// sets the result when it handled the message, and leaves every message alone with a light palette.
bool handle_dark_menu_bar(HWND window, UINT msg, WPARAM wp, LPARAM lp, const palette& colors, LRESULT& result);

}
