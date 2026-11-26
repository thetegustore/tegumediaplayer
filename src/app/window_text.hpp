#pragma once

#include <string>

#include <windows.h>

namespace tegu {

std::wstring window_text(HWND window);

// Sets the text only when it differs, so a box that shows the same text keeps its selection and
// scroll position.
void update_window_text(HWND window, const std::wstring& text);

}
