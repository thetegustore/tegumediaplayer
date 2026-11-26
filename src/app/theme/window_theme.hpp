#pragma once

#include "app/theme/palette.hpp"

#include <windows.h>

namespace tegu {

// The colors and visual style of a top-level window and its controls, in the light or the dark
// color mode. A window keeps one, applies it whenever its owner chooses a mode, and passes it each
// message first. In the light mode the window and its controls look as Windows draws them.
class window_theme {
public:
	window_theme() = default;
	~window_theme();

	window_theme(const window_theme&) = delete;
	window_theme& operator=(const window_theme&) = delete;

	// Themes the window's title bar and its controls, which must exist by now. The controls of a child
	// marked WS_EX_CONTROLPARENT are themed too, and that child passes their messages to handle().
	// Applying the light mode again also takes up changed system colors.
	void apply(HWND window, bool dark);

	const palette& colors() const { return m_colors; }

	// In the dark mode, draws the window's background, colors its controls, and draws the text of
	// its checkboxes and radio buttons, which Windows draws only black. Returns true and sets the
	// result when the message is handled.
	bool handle(HWND window, UINT msg, WPARAM wp, LPARAM lp, LRESULT& result);

private:
	palette m_colors = make_palette(false);
	HBRUSH m_face_brush = nullptr;
	HBRUSH m_field_brush = nullptr;
};

}
