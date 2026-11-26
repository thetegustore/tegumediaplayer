#include "app/theme/dark_menu_bar.hpp"

#include "app/gdi.hpp"
#include "app/ui_font.hpp"

#include <iterator>

namespace tegu {

namespace {

// The messages and structures Windows uses to let a window draw its menu bar, as other programs
// that draw dark menu bars, such as Notepad++, declare them
constexpr UINT uah_draw_menu = 0x0091;
constexpr UINT uah_draw_menu_item = 0x0092;

struct uah_menu {
	HMENU menu;
	HDC dc;
	DWORD flags;
};

union uah_menu_item_metrics {
	struct {
		DWORD cx;
		DWORD cy;
	} bar[2];
	struct {
		DWORD cx;
		DWORD cy;
	} popup[4];
};

struct uah_menu_popup_metrics {
	DWORD widths[4];
	DWORD update_max_widths : 2;
};

struct uah_menu_item {
	int position;
	uah_menu_item_metrics item_metrics;
	uah_menu_popup_metrics popup_metrics;
};

struct uah_draw_menu_item_info {
	DRAWITEMSTRUCT draw;
	uah_menu menu;
	uah_menu_item item;
};

// The menu bar in the window's own coordinates
RECT menu_bar_rect(HWND window) {
	MENUBARINFO info = {sizeof(info)};
	RECT bar = {};
	RECT frame;
	if (GetMenuBarInfo(window, OBJID_MENU, 0, &info) && GetWindowRect(window, &frame)) {
		bar = info.rcBar;
		OffsetRect(&bar, -frame.left, -frame.top);
	}
	return bar;
}

// Windows draws a light line between the menu bar and the client area, which the bar's own drawing
// doesn't reach
void cover_line_under_bar(HWND window, const palette& colors) {
	RECT bar = menu_bar_rect(window);
	if (IsRectEmpty(&bar))
		return;
	HDC dc = GetWindowDC(window);
	fill(dc, {bar.left, bar.bottom, bar.right, bar.bottom + 1}, colors.face);
	ReleaseDC(window, dc);
}

}

bool handle_dark_menu_bar(HWND window, UINT msg, WPARAM wp, LPARAM lp, const palette& colors, LRESULT& result) {
	if (!colors.dark)
		return false;

	switch (msg) {
	case uah_draw_menu: {
		auto* menu = reinterpret_cast<uah_menu*>(lp);
		fill(menu->dc, menu_bar_rect(window), colors.face);
		result = 0;
		return true;
	}

	case uah_draw_menu_item: {
		auto* info = reinterpret_cast<uah_draw_menu_item_info*>(lp);
		const DRAWITEMSTRUCT& item = info->draw;

		wchar_t text[256] = {};
		MENUITEMINFOW mii = {sizeof(mii), MIIM_STRING};
		mii.dwTypeData = text;
		mii.cch = UINT(std::size(text) - 1);
		GetMenuItemInfoW(info->menu.menu, UINT(info->item.position), TRUE, &mii);

		bool disabled = item.itemState & (ODS_GRAYED | ODS_DISABLED);
		bool hot = item.itemState & (ODS_HOTLIGHT | ODS_SELECTED);
		fill(item.hDC, item.rcItem, hot && !disabled ? colors.hot : colors.face);
		SetBkMode(item.hDC, TRANSPARENT);
		SetTextColor(item.hDC, disabled ? colors.gray_text : colors.text);
		UINT format = DT_CENTER | DT_SINGLELINE | DT_VCENTER | ((item.itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0);
		RECT r = item.rcItem;

		HFONT font = create_menu_font(GetDpiForWindow(window));
		HGDIOBJ old_font = font ? SelectObject(item.hDC, font) : nullptr;
		DrawTextW(item.hDC, text, -1, &r, format);
		if (font) {
			SelectObject(item.hDC, old_font);
			DeleteObject(font);
		}
		result = 0;
		return true;
	}

	case WM_NCPAINT:
	case WM_NCACTIVATE:
		result = DefWindowProcW(window, msg, wp, lp);
		cover_line_under_bar(window, colors);
		return true;
	}
	return false;
}

}
