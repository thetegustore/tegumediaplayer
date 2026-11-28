// A window's theme in the dark and the light mode: the colors it gives its controls, its
// background, the checkbox text it draws, and the messages it leaves alone. The window stays hidden.

#include "app/theme/window_theme.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <commctrl.h>

using namespace tegu;

namespace {

// A hidden window with a few kinds of controls
struct fixture {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 400, 300, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	HWND label = child(L"STATIC", 0);
	HWND box = child(L"EDIT", WS_BORDER);
	HWND read_only = child(L"EDIT", ES_READONLY);
	HWND check = child(L"BUTTON", BS_AUTOCHECKBOX);
	HWND push = child(L"BUTTON", BS_PUSHBUTTON);
	HWND list = child(WC_LISTVIEWW, LVS_REPORT);
	HDC dc = CreateCompatibleDC(nullptr);
	window_theme theme;

	fixture() {
		INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES};
		InitCommonControlsEx(&controls);
	}
	~fixture() {
		DeleteDC(dc);
		DestroyWindow(window);
	}

	HWND child(const wchar_t* cls, DWORD style) {
		return CreateWindowExW(0, cls, L"Text", WS_CHILD | style, 0, 0, 100, 20, window, nullptr, GetModuleHandleW(nullptr), nullptr);
	}

	bool send(UINT msg, WPARAM wp, LPARAM lp, LRESULT& result) { return theme.handle(window, msg, wp, lp, result); }

	// The control color message for the control, with the colors it set in the device context
	bool control_color(UINT msg, HWND control, LRESULT& brush) { return send(msg, reinterpret_cast<WPARAM>(dc), reinterpret_cast<LPARAM>(control), brush); }

	LRESULT custom_draw(HWND button, DWORD stage, bool& handled) {
		NMCUSTOMDRAW draw = {{button, 0, UINT(NM_CUSTOMDRAW)}, stage, dc, {0, 0, 100, 20}, 0, 0, 0};
		LRESULT result = 0;
		handled = send(WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&draw), result);
		return result;
	}
};

void dark_colors_text_and_backgrounds() {
	fixture f;
	f.theme.apply(f.window, true);
	const palette& dark = f.theme.colors();
	CHECK(dark.dark);

	LRESULT brush = 0;
	CHECK(f.control_color(WM_CTLCOLORSTATIC, f.label, brush) && brush != 0);
	CHECK(GetTextColor(f.dc) == dark.text && GetBkColor(f.dc) == dark.face);
	CHECK(f.control_color(WM_CTLCOLORSTATIC, f.read_only, brush) && GetBkColor(f.dc) == dark.field);
	CHECK(f.control_color(WM_CTLCOLOREDIT, f.box, brush) && GetBkColor(f.dc) == dark.field);
	CHECK(f.control_color(WM_CTLCOLORBTN, f.push, brush) && GetBkColor(f.dc) == dark.face);

	LRESULT erased = 0;
	CHECK(f.send(WM_ERASEBKGND, reinterpret_cast<WPARAM>(f.dc), 0, erased) && erased == 1);
	CHECK(ListView_GetBkColor(f.list) == dark.field && ListView_GetTextColor(f.list) == dark.text);
}

void dark_draws_the_text_of_checkboxes() {
	fixture f;
	f.theme.apply(f.window, true);
	bool handled = false;
	CHECK(f.custom_draw(f.check, CDDS_PREPAINT, handled) == CDRF_SKIPDEFAULT && handled);
	CHECK(f.custom_draw(f.check, CDDS_POSTPAINT, handled) == CDRF_DODEFAULT);

	// Push buttons draw their text in the dark style already
	f.custom_draw(f.push, CDDS_PREPAINT, handled);
	CHECK(!handled);
}

// The checkbox is drawn offscreen and lands on the target whole: its background past the text is the
// dark face, and the text puts pixels of the text color on it
void a_dark_checkbox_lands_on_the_target() {
	fixture f;
	f.theme.apply(f.window, true);
	const palette& dark = f.theme.colors();
	HDC screen = GetDC(nullptr);
	HBITMAP target = CreateCompatibleBitmap(screen, 100, 20);
	ReleaseDC(nullptr, screen);
	HGDIOBJ old = SelectObject(f.dc, target);
	RECT all = {0, 0, 100, 20};
	FillRect(f.dc, &all, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));

	bool handled = false;
	f.custom_draw(f.check, CDDS_PREPAINT, handled);
	CHECK(handled);
	CHECK(GetPixel(f.dc, 99, 0) == dark.face && GetPixel(f.dc, 99, 19) == dark.face);
	bool has_text = false;
	for (int x = 0; x < 100 && !has_text; x++) {
		for (int y = 0; y < 20 && !has_text; y++)
			has_text = GetPixel(f.dc, x, y) == dark.text;
	}
	CHECK(has_text);

	SelectObject(f.dc, old);
	DeleteObject(target);
}

void light_leaves_drawing_to_windows() {
	fixture f;
	f.theme.apply(f.window, true);
	f.theme.apply(f.window, false);
	CHECK(!f.theme.colors().dark);
	LRESULT result = 0;
	CHECK(!f.control_color(WM_CTLCOLORSTATIC, f.label, result));
	CHECK(!f.control_color(WM_CTLCOLOREDIT, f.box, result));
	CHECK(!f.send(WM_ERASEBKGND, reinterpret_cast<WPARAM>(f.dc), 0, result));
	bool handled = true;
	f.custom_draw(f.check, CDDS_PREPAINT, handled);
	CHECK(!handled);
	CHECK(ListView_GetBkColor(f.list) == GetSysColor(COLOR_WINDOW));
}

void other_messages_are_left_alone() {
	fixture f;
	f.theme.apply(f.window, true);
	LRESULT result = 0;
	CHECK(!f.send(WM_PAINT, 0, 0, result));
	CHECK(!f.send(WM_COMMAND, 1, 0, result));
	NMHDR click = {f.check, 0, UINT(NM_CLICK)};
	CHECK(!f.send(WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&click), result));
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"dark_colors_text_and_backgrounds", dark_colors_text_and_backgrounds},
		{"dark_draws_the_text_of_checkboxes", dark_draws_the_text_of_checkboxes},
		{"a_dark_checkbox_lands_on_the_target", a_dark_checkbox_lands_on_the_target},
		{"light_leaves_drawing_to_windows", light_leaves_drawing_to_windows},
		{"other_messages_are_left_alone", other_messages_are_left_alone},
	};
	return test::run_tests(tests);
}
