#include "app/options/option_rows.hpp"

#include "app/window_proc.hpp"
#include "app/window_text.hpp"
#include "ui_strings.hpp"

#include <commctrl.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <cwchar>

namespace tegu {

namespace {

// Sizes in pixels at 96 DPI
constexpr int label_width = 190;
constexpr int row_height = 24;
constexpr int row_gap = 8;
constexpr int choice_width = 220;
constexpr int choice_list_height = 200;
constexpr int number_width = 70;
constexpr int text_width = 160;
constexpr int button_width = 88;
constexpr int group_indent = 16;
constexpr int after_gap = 8;
constexpr int tooltip_width = 320;
constexpr int tooltip_show_ms = 30'000;

}

option_rows::~option_rows() {
	if (m_help_icon)
		DestroyIcon(m_help_icon);
	if (m_heading_font)
		DeleteObject(m_heading_font);
}

void option_rows::add_row(row r) {
	r.indent = m_indent;
	m_rows.push_back(std::move(r));
}

void option_rows::add_heading(const wchar_t* text) {
	m_indent = 0;
	row r;
	r.control = child(L"STATIC", text, SS_LEFT | SS_NOPREFIX);
	r.text = true;
	r.heading = true;
	add_row(r);
	m_indent = 1;
}

void option_rows::end_group() {
	m_indent = 0;
}

void option_rows::add_note(const wchar_t* text) {
	row r;
	r.control = child(L"STATIC", text, SS_LEFT | SS_NOPREFIX);
	r.text = true;
	add_row(r);
}

void option_rows::create(HWND window) {
	m_window = window;
	INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_UPDOWN_CLASS};
	InitCommonControlsEx(&controls);
}

HWND option_rows::child(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style) {
	HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(m_window, GWLP_HINSTANCE));
	return CreateWindowExW(ex_style, cls, text, WS_CHILD | WS_CLIPSIBLINGS | style, 0, 0, 0, 0, m_window, nullptr, instance, nullptr);
}

void option_rows::add_help(row& r, const wchar_t* help) {
	if (!help || !*help)
		return;

	// SS_NOTIFY lets the tooltip see the pointer on the icon
	r.help = child(L"STATIC", nullptr, SS_ICON | SS_CENTERIMAGE | SS_NOTIFY);

	if (!m_tooltip) {
		HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(m_window, GWLP_HINSTANCE));
		m_tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, m_window, nullptr, instance, nullptr);
		SendMessageW(m_tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, tooltip_show_ms);
	}
	TTTOOLINFOW tool = {sizeof(tool)};
	tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
	tool.hwnd = m_window;
	tool.uId = reinterpret_cast<UINT_PTR>(r.help);
	tool.lpszText = m_help_texts.emplace_back(help).data();
	SendMessageW(m_tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
}

HWND option_rows::add_check(const wchar_t* text, const wchar_t* help) {
	row r;
	// BS_NOTIFY tells the window when the box gets the focus, so a scrolled page can show it
	r.control = child(L"BUTTON", text, WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY);
	add_help(r, help);
	add_row(r);
	return r.control;
}

HWND option_rows::add_choice(const wchar_t* label, const std::vector<std::wstring>& names, const wchar_t* help) {
	return add_combo_box(label, names, help, CBS_DROPDOWNLIST);
}

HWND option_rows::add_editable_choice(const wchar_t* label, const std::vector<std::wstring>& names, const wchar_t* help) {
	return add_combo_box(label, names, help, CBS_DROPDOWN | CBS_AUTOHSCROLL);
}

HWND option_rows::add_combo_box(const wchar_t* label, const std::vector<std::wstring>& names, const wchar_t* help, DWORD style) {
	row r;
	r.label = child(L"STATIC", label, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
	r.control = child(L"COMBOBOX", nullptr, WS_TABSTOP | WS_VSCROLL | style);
	for (const std::wstring& name : names)
		SendMessageW(r.control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
	add_help(r, help);
	add_row(r);
	return r.control;
}

HWND option_rows::add_number(const wchar_t* label, int_range range, const wchar_t* unit, const wchar_t* help) {
	row r;
	r.label = child(L"STATIC", label, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
	// ES_NUMBER allows digits only, so ranges that include negatives omit it
	DWORD edit_style = WS_TABSTOP | ES_RIGHT | ES_AUTOHSCROLL | (range.min >= 0 ? ES_NUMBER : 0);
	r.control = child(L"EDIT", nullptr, edit_style, WS_EX_CLIENTEDGE);
	r.arrows = child(UPDOWN_CLASSW, nullptr, UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_NOTHOUSANDS);
	SendMessageW(r.arrows, UDM_SETBUDDY, reinterpret_cast<WPARAM>(r.control), 0);
	SendMessageW(r.arrows, UDM_SETRANGE32, range.min, range.max);
	r.after = child(L"STATIC", unit, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
	add_help(r, help);
	add_row(r);
	return r.arrows;
}

HWND option_rows::add_decimal(const wchar_t* label, const wchar_t* help) {
	row r;
	r.label = child(L"STATIC", label, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
	r.control = child(L"EDIT", nullptr, WS_TABSTOP | ES_RIGHT | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
	// A range keeps the arrows usable, and the page keeps their position from moving in it
	r.arrows = child(UPDOWN_CLASSW, nullptr, UDS_ALIGNRIGHT | UDS_ARROWKEYS);
	SendMessageW(r.arrows, UDM_SETBUDDY, reinterpret_cast<WPARAM>(r.control), 0);
	SendMessageW(r.arrows, UDM_SETRANGE32, 0, 2);
	SendMessageW(r.arrows, UDM_SETPOS32, 0, 1);
	add_help(r, help);
	add_row(r);
	return r.control;
}

HWND option_rows::add_path(const wchar_t* label, HWND& browse, const wchar_t* help) {
	row r;
	r.label = child(L"STATIC", label, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
	r.control = child(L"EDIT", nullptr, WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
	r.button = child(L"BUTTON", ui_string(str::option_rows::browse).data(), WS_TABSTOP | BS_PUSHBUTTON | BS_NOTIFY);
	r.wide = true;
	add_help(r, help);
	add_row(r);
	browse = r.button;
	return r.control;
}

HWND option_rows::add_text(const wchar_t* label, const wchar_t* help) {
	row r;
	r.label = child(L"STATIC", label, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
	r.control = child(L"EDIT", nullptr, WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
	add_help(r, help);
	if (r.help)
		r.box = true;
	else
		r.wide = true;
	add_row(r);
	return r.control;
}

int option_rows::layout(const RECT& area, HFONT font) {
	auto px = [&](int pixels) { return dpi_scale(m_window, pixels); };

	// The question mark comes in the size of small icons at the window's DPI
	int icon_size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(m_window));
	if (icon_size != m_help_icon_size) {
		HICON icon = nullptr;
		if (SUCCEEDED(LoadIconWithScaleDown(nullptr, IDI_QUESTION, icon_size, icon_size, &icon))) {
			for (const row& r : m_rows) {
				if (r.help)
					SendMessageW(r.help, STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);
			}
			if (m_help_icon)
				DestroyIcon(m_help_icon);
			m_help_icon = icon;
			m_help_icon_size = icon_size;
		}
	}
	if (m_tooltip)
		SendMessageW(m_tooltip, TTM_SETMAXTIPWIDTH, 0, px(tooltip_width));

	// Headings in a heavier weight of the font. The heading font is made again only when it no longer
	// matches, and a control gets a font only when it has another, since setting one redraws it.
	LOGFONTW heading = {};
	GetObjectW(font, sizeof(heading), &heading);
	heading.lfWeight = FW_SEMIBOLD;
	LOGFONTW current = {};
	bool heading_matches = m_heading_font && GetObjectW(m_heading_font, sizeof(current), &current) == sizeof(current)
		&& std::memcmp(&current, &heading, offsetof(LOGFONTW, lfFaceName)) == 0
		&& std::wcscmp(current.lfFaceName, heading.lfFaceName) == 0;
	HFONT old_heading = nullptr;
	if (!heading_matches) {
		old_heading = m_heading_font;
		m_heading_font = CreateFontIndirectW(&heading);
	}
	bool font_changed = false;
	for (const row& r : m_rows) {
		HFONT wanted = r.heading ? m_heading_font : font;
		for (HWND c : {r.label, r.control, r.after, r.button}) {
			if (c && reinterpret_cast<HFONT>(SendMessageW(c, WM_GETFONT, 0, 0)) != wanted) {
				SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(wanted), FALSE);
				font_changed = true;
			}
		}
	}
	if (old_heading)
		DeleteObject(old_heading);

	HDWP defer = BeginDeferWindowPos(int(m_rows.size()) * 5);
	auto place = [&](HWND c, int x, int y, int w, int h) {
		w = std::max(0, w);
		h = std::max(0, h);
		constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
		if (defer)
			defer = DeferWindowPos(defer, c, nullptr, x, y, w, h, flags);
		if (!defer)
			SetWindowPos(c, nullptr, x, y, w, h, flags);
	};

	int y = area.top;
	int control_left = area.left + px(label_width);
	for (const row& r : m_rows) {
		// The rows of a group are indented, and their controls stay in the column of the others
		int left = area.left + r.indent * px(group_indent);
		if (r.label)
			place(r.label, left, y, control_left - left, px(row_height));

		int after_left = control_left;
		if (r.text) {
			// Text wraps onto as many lines as it needs
			RECT measured = {0, 0, area.right - left, 0};
			HDC dc = GetDC(r.control);
			HGDIOBJ old = SelectObject(dc, r.heading ? m_heading_font : font);
			DrawTextW(dc, window_text(r.control).c_str(), -1, &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
			SelectObject(dc, old);
			ReleaseDC(r.control, dc);
			int height = std::max(int(measured.bottom), px(row_height));
			place(r.control, left, y, area.right - left, height);
			y += height + px(row_gap);
			continue;
		}

		// The question mark goes after the control
		int help_left = 0;
		int help_gap = px(after_gap) / 2;
		if (!r.label) {
			// A check box ends where a drop-down list does
			int right = r.help ? control_left + px(choice_width) : area.right;
			place(r.control, left, y, right - left, px(row_height));
			help_left = right + help_gap;
		} else if (r.wide) {
			int right = r.help ? area.right - px(row_height) - help_gap : area.right;
			int button_left = r.button ? right - px(button_width) : right;
			place(r.control, control_left, y, button_left - control_left - (r.button ? px(after_gap) : 0), px(row_height));
			if (r.button)
				place(r.button, button_left, y, px(button_width), px(row_height));
			help_left = right + help_gap;
		} else if (r.arrows) {
			place(r.control, control_left, y, px(number_width), px(row_height));
			after_left += px(number_width);
			help_left = after_left + help_gap;
		} else if (r.box) {
			place(r.control, control_left, y, px(text_width), px(row_height));
			help_left = control_left + px(text_width) + help_gap;
		} else {
			// A drop-down list's height includes its open list
			place(r.control, control_left, y, px(choice_width), px(choice_list_height));
			help_left = control_left + px(choice_width) + help_gap;
		}
		if (r.after && r.help) {
			RECT measured = {};
			HDC dc = GetDC(r.after);
			HGDIOBJ old = SelectObject(dc, font);
			DrawTextW(dc, window_text(r.after).c_str(), -1, &measured, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
			SelectObject(dc, old);
			ReleaseDC(r.after, dc);
			int after_x = after_left + px(after_gap);
			int after_w = std::max(0, int(measured.right));
			place(r.after, after_x, y, after_w, px(row_height));
			place(r.help, after_x + after_w + help_gap, y, px(row_height), px(row_height));
		} else {
			if (r.help)
				place(r.help, help_left, y, px(row_height), px(row_height));
			if (r.after)
				place(r.after, after_left + px(after_gap), y, area.right - after_left - px(after_gap), px(row_height));
		}
		y += px(row_height) + px(row_gap);
	}
	if (defer)
		EndDeferWindowPos(defer);

	// The arrows take their place inside each box's right end once the boxes are placed, which also
	// enables them
	for (const row& r : m_rows) {
		if (r.arrows) {
			SendMessageW(r.arrows, UDM_SETBUDDY, reinterpret_cast<WPARAM>(r.control), 0);
			EnableWindow(r.arrows, IsWindowEnabled(r.control));
		}
	}
	if (font_changed && IsWindowVisible(m_window))
		InvalidateRect(m_window, nullptr, TRUE);
	return y;
}

void option_rows::show(bool visible) {
	for (const row& r : m_rows) {
		for (HWND c : {r.label, r.control, r.arrows, r.after, r.help, r.button}) {
			if (c)
				ShowWindow(c, visible ? SW_SHOWNA : SW_HIDE);
		}
	}
}

void option_rows::enable(HWND control, bool enabled) {
	for (const row& r : m_rows) {
		if (r.control != control && r.arrows != control)
			continue;
		for (HWND c : {r.label, r.control, r.arrows, r.after, r.help, r.button}) {
			if (c)
				EnableWindow(c, enabled);
		}
	}
}

bool checked(HWND check) {
	return SendMessageW(check, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void set_checked(HWND check, bool on) {
	SendMessageW(check, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
}

int number(HWND arrows) {
	int low = 0, high = 0;
	SendMessageW(arrows, UDM_GETRANGE32, reinterpret_cast<WPARAM>(&low), reinterpret_cast<LPARAM>(&high));
	BOOL error = FALSE;
	auto value = int(SendMessageW(arrows, UDM_GETPOS32, 0, reinterpret_cast<LPARAM>(&error)));
	return std::clamp(value, low, high);
}

void set_number(HWND arrows, int value) {
	SendMessageW(arrows, UDM_SETPOS32, 0, value);
}

int selected(HWND list) {
	return int(SendMessageW(list, CB_GETCURSEL, 0, 0));
}

void select(HWND list, int index) {
	SendMessageW(list, CB_SETCURSEL, index, 0);
}

}
