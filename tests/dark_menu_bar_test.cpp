// Drawing a menu bar dark: the messages it takes with a dark palette and leaves alone with a light
// one. The window stays hidden.

#include "app/theme/dark_menu_bar.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

// Windows sends this with a menu, a device context and flags to let a window draw its menu bar
constexpr UINT uah_draw_menu = 0x0091;

struct uah_menu {
	HMENU menu;
	HDC dc;
	DWORD flags;
};

// A hidden window with a menu bar
struct fixture {
	HMENU menu = CreateMenu();
	HWND window = nullptr;
	HDC dc = CreateCompatibleDC(nullptr);

	fixture() {
		AppendMenuW(menu, MF_STRING, 1, L"&Media");
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, nullptr, menu, GetModuleHandleW(nullptr), nullptr);
	}
	~fixture() {
		DeleteDC(dc);
		DestroyWindow(window);
	}

	bool draw_menu(const palette& colors) {
		uah_menu info = {menu, dc, 0};
		LRESULT result = 1;
		return handle_dark_menu_bar(window, uah_draw_menu, 0, reinterpret_cast<LPARAM>(&info), colors, result) && result == 0;
	}
};

void dark_draws_the_menu_bar() {
	fixture f;
	CHECK(f.draw_menu(make_palette(true)));
}

void light_leaves_the_menu_bar_to_windows() {
	fixture f;
	CHECK(!f.draw_menu(make_palette(false)));
	LRESULT result = 0;
	CHECK(!handle_dark_menu_bar(f.window, WM_NCPAINT, 1, 0, make_palette(false), result));
	CHECK(!handle_dark_menu_bar(f.window, WM_NCACTIVATE, TRUE, 0, make_palette(false), result));
}

void other_messages_are_left_alone() {
	fixture f;
	LRESULT result = 0;
	CHECK(!handle_dark_menu_bar(f.window, WM_PAINT, 0, 0, make_palette(true), result));
	CHECK(!handle_dark_menu_bar(f.window, WM_COMMAND, 1, 0, make_palette(true), result));
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"dark_draws_the_menu_bar", dark_draws_the_menu_bar},
		{"light_leaves_the_menu_bar_to_windows", light_leaves_the_menu_bar_to_windows},
		{"other_messages_are_left_alone", other_messages_are_left_alone},
	};
	return test::run_tests(tests);
}
