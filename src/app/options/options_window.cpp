#include "app/options/options_window.hpp"

#include "app/options/options_pages.hpp"
#include "app/owned_window.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "ui_strings.hpp"

#include <commctrl.h>

#include <algorithm>
#include <string>

namespace tegu {

namespace {

constexpr wchar_t class_name[] = L"tegu_options_window";
constexpr wchar_t pages_area_class[] = L"tegu_options_pages";

// Sizes in pixels at 96 DPI
constexpr int client_width = 720;
constexpr int client_height = 460;
constexpr int margin = 12;
constexpr int list_width = 150;
constexpr int heading_height = 32;
constexpr int button_width = 88;
constexpr int button_height = 26;
constexpr int scroll_line = 32; // what an arrow of the scroll bar scrolls by

}

options_window::~options_window() {
	// Destroying the object isn't the user closing the window
	m_cb = {};
	if (m_hwnd)
		DestroyWindow(m_hwnd);
	if (m_font)
		DeleteObject(m_font);
	if (m_heading_font)
		DeleteObject(m_heading_font);
}

bool options_window::create(HINSTANCE instance, HWND owner, const settings& values, std::span<const plugin_description> plugins, callbacks cb) {
	m_opening_values = values;
	m_cb = std::move(cb);
	m_pages = make_options_pages(plugins);

	register_owned_window_class(instance, class_name, member_window_proc<options_window, &options_window::handle>);
	m_hwnd = create_owned_window(instance, owner, class_name, ui_string(str::options_window::title).data(), {client_width, client_height}, this);
	if (!m_hwnd)
		return false;

	m_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(category_list_id), instance, nullptr);
	m_heading = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(heading_id), instance, nullptr);

	// The pages' controls go in an area of their own, so a page can scroll without covering the rest.
	// WS_EX_CONTROLPARENT lets Tab reach its controls.
	WNDCLASSEXW area_class = {sizeof(area_class)};
	area_class.lpfnWndProc = member_window_proc<options_window, &options_window::handle_pages_area>;
	area_class.hInstance = instance;
	area_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	area_class.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
	area_class.lpszClassName = pages_area_class;
	RegisterClassExW(&area_class);
	m_pages_area = CreateWindowExW(WS_EX_CONTROLPARENT, pages_area_class, nullptr, WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 0, 0, 0, 0, m_hwnd, nullptr, instance, this);

	m_save = CreateWindowExW(0, L"BUTTON", ui_string(str::options_window::save).data(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(IDOK), instance, nullptr);
	m_cancel = CreateWindowExW(0, L"BUTTON", ui_string(str::options_window::cancel).data(), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);
	if (!m_list || !m_heading || !m_pages_area || !m_save || !m_cancel)
		return false;

	for (const auto& page : m_pages) {
		std::wstring entry = (page->nested() ? L"    " : L"") + std::wstring(page->title());
		SendMessageW(m_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.c_str()));
		page->create(m_pages_area);
		page->load(m_opening_values);
	}
	m_loaded = true;

	update_fonts();
	layout();
	select_page(0);
	return true;
}

settings options_window::shown_values() const {
	settings values = m_opening_values;
	for (const auto& page : m_pages)
		page->store(values);
	return values;
}

void options_window::show() {
	show_owned_window(m_hwnd, m_list);
}

std::string_view options_window::current_page() const {
	return m_pages.empty() ? std::string_view() : m_pages[m_current]->id();
}

void options_window::select_page(size_t index) {
	if (index >= m_pages.size())
		return;
	bool visible = IsWindowVisible(m_pages_area) != FALSE;
	if (visible)
		SendMessageW(m_pages_area, WM_SETREDRAW, FALSE, 0);
	m_pages[m_current]->show(false);
	m_current = index;
	m_scroll = 0;
	layout_pages(false, !visible);
	m_pages[m_current]->show(true);
	if (visible) {
		SendMessageW(m_pages_area, WM_SETREDRAW, TRUE, 0);
		RedrawWindow(m_pages_area, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
	}
	SetWindowTextW(m_heading, std::wstring(m_pages[m_current]->title()).c_str());
	SendMessageW(m_list, LB_SETCURSEL, index, 0);
}

void options_window::layout_pages(bool all_pages, bool redraw_scrollbar) {
	// Showing or hiding the scroll bar changes the width, and a page that got shorter, such as after a
	// DPI change, scrolls back. Either places the pages once more.
	for (int pass = 0; pass < 3; pass++) {
		RECT client;
		GetClientRect(m_pages_area, &client);
		int bottom = client.bottom;
		for (size_t i = 0; i < m_pages.size(); i++) {
			if (!all_pages && i != m_current)
				continue;
			int scroll = i == m_current ? m_scroll : 0;
			int page_bottom = m_pages[i]->layout({0, -scroll, client.right, client.bottom - scroll}, m_font);
			if (i == m_current)
				bottom = page_bottom + scroll;
		}

		int most = std::max(0, bottom - int(client.bottom));
		if (m_scroll > most) {
			m_scroll = most;
			continue;
		}
		SCROLLINFO info = {sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, std::max(0, bottom - 1), UINT(client.bottom), m_scroll};
		SetScrollInfo(m_pages_area, SB_VERT, &info, redraw_scrollbar ? TRUE : FALSE);
		RECT after;
		GetClientRect(m_pages_area, &after);
		if (after.right == client.right)
			break;
	}
}

void options_window::scroll_to(int position) {
	SCROLLINFO info = {sizeof(info), SIF_RANGE | SIF_PAGE};
	GetScrollInfo(m_pages_area, SB_VERT, &info);
	position = std::clamp(position, 0, std::max(0, info.nMax + 1 - int(info.nPage)));
	if (position == m_scroll)
		return;
	int delta = m_scroll - position;
	m_scroll = position;
	SCROLLINFO pos = {sizeof(pos), SIF_POS};
	pos.nPos = m_scroll;
	SetScrollInfo(m_pages_area, SB_VERT, &pos, TRUE);
	ScrollWindowEx(m_pages_area, 0, delta, nullptr, nullptr, nullptr, nullptr, SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
	RedrawWindow(m_pages_area, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
}

void options_window::scroll_into_view(HWND control) {
	if (GetParent(control) != m_pages_area)
		return;
	RECT area, r;
	GetClientRect(m_pages_area, &area);
	GetWindowRect(control, &r);
	MapWindowPoints(nullptr, m_pages_area, reinterpret_cast<POINT*>(&r), 2);
	if (r.top < 0)
		scroll_to(m_scroll + r.top);
	else if (r.bottom > area.bottom)
		scroll_to(m_scroll + std::min(r.bottom - area.bottom, r.top));
}

LRESULT options_window::handle_pages_area(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
	// The pages' controls tell the window what they do, as if they were its own
	case WM_COMMAND:
	case WM_NOTIFY:
		return SendMessageW(m_hwnd, msg, wp, lp);

	case WM_VSCROLL: {
		SCROLLINFO info = {sizeof(info), SIF_ALL};
		GetScrollInfo(hwnd, SB_VERT, &info);
		int line = dpi_scale(hwnd, scroll_line);
		switch (LOWORD(wp)) {
		case SB_LINEUP:
			scroll_to(m_scroll - line);
			break;
		case SB_LINEDOWN:
			scroll_to(m_scroll + line);
			break;
		case SB_PAGEUP:
			scroll_to(m_scroll - int(info.nPage));
			break;
		case SB_PAGEDOWN:
			scroll_to(m_scroll + int(info.nPage));
			break;
		case SB_THUMBTRACK:
		case SB_THUMBPOSITION:
			scroll_to(info.nTrackPos);
			break;
		case SB_TOP:
			scroll_to(0);
			break;
		case SB_BOTTOM:
			scroll_to(info.nMax);
			break;
		}
		return 0;
	}

	case WM_MOUSEWHEEL: {
		UINT lines = 3;
		SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
		int notches = GET_WHEEL_DELTA_WPARAM(wp);
		scroll_to(m_scroll - MulDiv(notches, int(lines) * dpi_scale(hwnd, scroll_line) / 3, WHEEL_DELTA));
		return 0;
	}
	}
	if (LRESULT themed; m_theme.handle(hwnd, msg, wp, lp, themed))
		return themed;
	return DefWindowProcW(hwnd, msg, wp, lp);
}

void options_window::update_fonts() {
	if (m_font)
		DeleteObject(m_font);
	if (m_heading_font)
		DeleteObject(m_heading_font);
	UINT dpi = GetDpiForWindow(m_hwnd);
	m_font = create_message_font(dpi);
	m_heading_font = create_message_font(dpi, 150, FW_SEMIBOLD);
	for (HWND child : {m_list, m_save, m_cancel})
		SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
	SendMessageW(m_heading, WM_SETFONT, reinterpret_cast<WPARAM>(m_heading_font), TRUE);
}

void options_window::layout() {
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };

	// Buttons in the bottom right corner, the list down the left, and the page beside it
	int button_top = client.bottom - px(margin) - px(button_height);
	int cancel_left = client.right - px(margin) - px(button_width);
	int save_left = cancel_left - px(margin / 2) - px(button_width);
	SetWindowPos(m_save, nullptr, save_left, button_top, px(button_width), px(button_height), SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(m_cancel, nullptr, cancel_left, button_top, px(button_width), px(button_height), SWP_NOZORDER | SWP_NOACTIVATE);

	int content_bottom = button_top - px(margin);
	SetWindowPos(m_list, nullptr, px(margin), px(margin), px(list_width), std::max(0, content_bottom - px(margin)), SWP_NOZORDER | SWP_NOACTIVATE);

	int page_left = px(margin) + px(list_width) + px(margin);
	int page_right = client.right - px(margin);
	SetWindowPos(m_heading, nullptr, page_left, px(margin), std::max(0, page_right - page_left), px(heading_height), SWP_NOZORDER | SWP_NOACTIVATE);

	int area_top = px(margin) + px(heading_height) + px(margin / 2);
	SetWindowPos(m_pages_area, nullptr, page_left, area_top, std::max(0, page_right - page_left), std::max(0, content_bottom - area_top), SWP_NOZORDER | SWP_NOACTIVATE);
	bool visible = IsWindowVisible(m_pages_area) != FALSE;
	if (visible)
		SendMessageW(m_pages_area, WM_SETREDRAW, FALSE, 0);
	layout_pages(true, !visible);
	if (visible) {
		SendMessageW(m_pages_area, WM_SETREDRAW, TRUE, 0);
		RedrawWindow(m_pages_area, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
	}
}

LRESULT options_window::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (LRESULT themed; m_theme.handle(hwnd, msg, wp, lp, themed))
		return themed;

	switch (msg) {
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case category_list_id:
			if (HIWORD(wp) == LBN_SELCHANGE) {
				LRESULT index = SendMessageW(m_list, LB_GETCURSEL, 0, 0);
				if (index != LB_ERR)
					select_page(size_t(index));
				return 0;
			}
			break;
		case IDOK:
			m_saved = true;
			if (m_cb.save)
				m_cb.save(shown_values());
			DestroyWindow(hwnd);
			return 0;
		case IDCANCEL:
			DestroyWindow(hwnd);
			return 0;
		}

		// The pages' own controls. A change takes effect at once, but changes the pages make while
		// they load the settings aren't the user's.
		if (lp) {
			UINT code = HIWORD(wp);
			if (code == EN_SETFOCUS || code == CBN_SETFOCUS || code == BN_SETFOCUS)
				scroll_into_view(reinterpret_cast<HWND>(lp));
			bool handled = false;
			for (const auto& page : m_pages)
				handled = page->command(reinterpret_cast<HWND>(lp), code) || handled;
			if (m_loaded && (code == EN_CHANGE || code == CBN_SELCHANGE || code == BN_CLICKED)) {
				if (m_cb.change)
					m_cb.change(shown_values());
				handled = true;
			}
			if (handled)
				return 0;
		}
		break;

	case WM_NOTIFY: {
		// The pages' own controls, where a change takes effect at once as for WM_COMMAND
		const auto& header = *reinterpret_cast<const NMHDR*>(lp);
		if (header.code == NM_SETFOCUS)
			scroll_into_view(header.hwndFrom);
		for (const auto& page : m_pages) {
			LRESULT result = 0;
			bool changed = false;
			if (!page->notify(header, result, changed))
				continue;
			if (changed && m_loaded && m_cb.change)
				m_cb.change(shown_values());
			return result;
		}
		break;
	}

	case DM_GETDEFID:
		// IsDialogMessage asks this when Enter is pressed
		return MAKELRESULT(IDOK, DC_HASDEFID);

	case WM_CLOSE:
		DestroyWindow(hwnd);
		return 0;

	case WM_DPICHANGED:
		move_to_dpi_rect(hwnd, lp);
		update_fonts();
		layout();
		return 0;

	case WM_NCDESTROY: {
		// Closing without Save puts back the settings the window opened with. Nothing of this object
		// is used after the closed callback, which may destroy it.
		LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
		m_hwnd = nullptr;
		if (!m_saved && m_cb.change)
			m_cb.change(m_opening_values);
		auto closed = std::move(m_cb.closed);
		if (closed)
			closed();
		return result;
	}
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

}
