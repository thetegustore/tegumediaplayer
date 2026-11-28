// The rows of an options page: the fonts their controls get from each layout. The window stays
// hidden.

#include "app/options/option_rows.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

HFONT font_of(HWND control) {
	return reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
}

// A font with the given height, freed with the test
struct test_font {
	HFONT font;
	explicit test_font(int height) {
		LOGFONTW spec = {};
		spec.lfHeight = height;
		wcscpy_s(spec.lfFaceName, L"Segoe UI");
		font = CreateFontIndirectW(&spec);
	}
	~test_font() { DeleteObject(font); }
};

void each_layout_gives_every_row_the_font() {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 600, 400, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	CHECK(window != nullptr);
	test_font small(-12), large(-16);
	RECT area = {0, 0, 600, 400};
	{
		option_rows rows;
		rows.create(window);
		HWND first = rows.add_check(L"First");
		rows.layout(area, small.font);
		CHECK(font_of(first) == small.font);

		// A row added after a layout gets the font from the next one, even when the font is the same
		HWND later = rows.add_check(L"Later");
		rows.layout(area, small.font);
		CHECK(font_of(later) == small.font);

		// A new font reaches every row
		rows.layout(area, large.font);
		CHECK(font_of(first) == large.font && font_of(later) == large.font);
	}
	DestroyWindow(window);
}

}

int main() {
	const test::test_case tests[] = {
		{"each_layout_gives_every_row_the_font", each_layout_gives_every_row_the_font},
	};
	return test::run_tests(tests);
}
