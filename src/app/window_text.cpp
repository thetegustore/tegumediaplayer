#include "app/window_text.hpp"

namespace tegu {

std::wstring window_text(HWND window) {
	std::wstring text(size_t(GetWindowTextLengthW(window)), L'\0');
	GetWindowTextW(window, text.data(), int(text.size()) + 1);
	return text;
}

void update_window_text(HWND window, const std::wstring& text) {
	if (window_text(window) != text)
		SetWindowTextW(window, text.c_str());
}

}
