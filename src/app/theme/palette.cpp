#include "app/theme/palette.hpp"

namespace tegu {

palette make_palette(bool dark) {
	if (!dark) {
		return {
			.dark = false,
			.face = GetSysColor(COLOR_BTNFACE),
			.field = GetSysColor(COLOR_WINDOW),
			.text = GetSysColor(COLOR_BTNTEXT),
			.gray_text = GetSysColor(COLOR_GRAYTEXT),
			.border = GetSysColor(COLOR_BTNSHADOW),
			.highlight = GetSysColor(COLOR_HIGHLIGHT),
			.highlight_text = GetSysColor(COLOR_HIGHLIGHTTEXT),
			.hot = GetSysColor(COLOR_MENUHILIGHT),
		};
	}
	// Windows' dark mode has no system colors, so these follow the colors its own dark windows use
	return {
		.dark = true,
		.face = RGB(32, 32, 32),
		.field = RGB(43, 43, 43),
		.text = RGB(255, 255, 255),
		.gray_text = RGB(128, 128, 128),
		.border = RGB(85, 85, 85),
		.highlight = GetSysColor(COLOR_HIGHLIGHT),
		.highlight_text = RGB(255, 255, 255),
		.hot = RGB(65, 65, 65),
	};
}

}
