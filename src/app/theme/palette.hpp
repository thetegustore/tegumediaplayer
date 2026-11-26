#pragma once

#include <windows.h>

namespace tegu {

// The colors the player's windows draw with, in the light or the dark color mode
struct palette {
	bool dark = false;
	COLORREF face;           // window and control bar backgrounds
	COLORREF field;          // boxes and lists that hold content
	COLORREF text;
	COLORREF gray_text;      // disabled text
	COLORREF border;         // lines around boxes and meters
	COLORREF highlight;      // filled parts, such as played time, and chosen items
	COLORREF highlight_text;
	COLORREF hot;            // a menu bar item under the pointer
};

// The light palette is the system's own colors, and the dark one matches Windows' dark mode.
palette make_palette(bool dark);

}
