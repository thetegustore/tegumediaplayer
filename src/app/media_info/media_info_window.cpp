#include "app/media_info/media_info_window.hpp"

#include "app/owned_window.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "app/window_text.hpp"
#include "ui_strings.hpp"

#include <commctrl.h>

#include <algorithm>

namespace tegu {

namespace {

constexpr wchar_t class_name[] = L"tegu_media_info_window";

constexpr UINT_PTR refresh_timer = 1;
constexpr UINT refresh_interval_ms = 1000;

// Sizes in pixels at 96 DPI
constexpr int client_width = 640;
constexpr int client_height = 560;
constexpr int min_width = 480;
constexpr int min_height = 480;
constexpr int margin = 12;
constexpr int page_margin = 8;
constexpr int location_label_width = 64;
constexpr int field_height = 23;
constexpr int button_width = 88;
constexpr int button_height = 26;

}

media_info_window::~media_info_window() {
	// Destroying the object isn't the user closing the window
	m_closed = nullptr;
	if (m_hwnd)
		DestroyWindow(m_hwnd);
	if (m_font)
		DeleteObject(m_font);
}

bool media_info_window::create(HINSTANCE instance, HWND owner, std::function<media_snapshot()> source, std::function<void()> closed) {
	m_source = std::move(source);
	m_closed = std::move(closed);
	m_tabs = make_info_tabs();
	INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_TAB_CLASSES};
	InitCommonControlsEx(&controls);

	register_owned_window_class(instance, class_name, member_window_proc<media_info_window, &media_info_window::handle>);
	m_hwnd = create_owned_window(instance, owner, class_name, ui_string(str::media_info_window::title).data(), {client_width, client_height}, this, true);
	if (!m_hwnd)
		return false;

	auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style, int id) {
		return CreateWindowExW(ex_style, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(intptr_t(id)), instance, nullptr);
	};
	m_tab_strip = child(WC_TABCONTROLW, nullptr, WS_TABSTOP, 0, tab_id);
	m_location_label = child(L"STATIC", ui_string(str::media_info_window::location).data(), SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 0, 0);
	m_location = child(L"EDIT", nullptr, WS_TABSTOP | ES_READONLY | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, location_id);
	m_close = child(L"BUTTON", ui_string(str::media_info_window::close).data(), WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK);
	if (!m_tab_strip || !m_location_label || !m_location || !m_close)
		return false;

	for (size_t i = 0; i < m_tabs.size(); i++) {
		std::wstring title(m_tabs[i]->title());
		TCITEMW item = {};
		item.mask = TCIF_TEXT;
		item.pszText = title.data();
		TabCtrl_InsertItem(m_tab_strip, int(i), &item);
		m_tabs[i]->create(m_hwnd);
	}

	update_fonts();
	layout();
	m_tabs[0]->show(true);
	select_tab(0);
	SetTimer(m_hwnd, refresh_timer, refresh_interval_ms, nullptr);
	return true;
}

void media_info_window::apply_theme(bool dark) {
	m_theme.apply(m_hwnd, dark);
	for (const auto& tab : m_tabs)
		tab->colors_changed(m_theme.colors());
}

void media_info_window::show(info_tab_id tab) {
	for (size_t i = 0; i < m_tabs.size(); i++) {
		if (m_tabs[i]->id() == tab)
			select_tab(i);
	}
	show_owned_window(m_hwnd, m_tabs[m_current]->focus());
}

info_tab_id media_info_window::current_tab() const {
	return m_tabs[m_current]->id();
}

void media_info_window::select_tab(size_t index) {
	if (index >= m_tabs.size())
		return;
	if (index != m_current) {
		m_tabs[m_current]->show(false);
		m_current = index;
		m_tabs[m_current]->show(true);
	}
	TabCtrl_SetCurSel(m_tab_strip, int(index));
	refresh();
}

void media_info_window::refresh() {
	media_snapshot now = m_source ? m_source() : media_snapshot{};
	m_tabs[m_current]->refresh(now);
	update_window_text(m_location, now.info ? now.info->path : std::wstring());
}

void media_info_window::update_fonts() {
	if (m_font)
		DeleteObject(m_font);
	m_font = create_message_font(GetDpiForWindow(m_hwnd));
	for (HWND c : {m_tab_strip, m_location_label, m_location, m_close})
		SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
}

void media_info_window::layout() {
	// The window gets sizes before its controls exist
	if (!m_close)
		return;
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };
	auto place = [](HWND c, int x, int y, int w, int h) { SetWindowPos(c, nullptr, x, y, std::max(0, w), std::max(0, h), SWP_NOZORDER | SWP_NOACTIVATE); };

	// Close in the bottom right corner with the location above it, and the tabs over the rest
	int width = std::max(0, int(client.right) - 2 * px(margin));
	int button_top = client.bottom - px(margin) - px(button_height);
	place(m_close, client.right - px(margin) - px(button_width), button_top, px(button_width), px(button_height));
	int location_top = button_top - px(margin) - px(field_height);
	place(m_location_label, px(margin), location_top, px(location_label_width), px(field_height));
	place(m_location, px(margin) + px(location_label_width), location_top, width - px(location_label_width), px(field_height));

	// The tab control is only as tall as its row of tabs, so it never paints over a page
	RECT page = {0, 0, width, location_top};
	TabCtrl_AdjustRect(m_tab_strip, FALSE, &page);
	int strip_height = std::max(0, int(page.top) - px(2));
	place(m_tab_strip, px(margin), px(margin), width, strip_height);
	RECT area = {px(margin), px(margin) + strip_height + px(page_margin), px(margin) + width, location_top - px(margin)};
	for (const auto& tab : m_tabs)
		tab->layout(area, m_font);
}

LRESULT media_info_window::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (LRESULT themed; m_theme.handle(hwnd, msg, wp, lp, themed))
		return themed;

	switch (msg) {
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case IDOK:
		case IDCANCEL:
			DestroyWindow(hwnd);
			return 0;
		}
		break;

	case WM_NOTIFY: {
		const auto& header = *reinterpret_cast<const NMHDR*>(lp);
		if (header.hwndFrom == m_tab_strip && header.code == TCN_SELCHANGE) {
			select_tab(size_t(std::max(TabCtrl_GetCurSel(m_tab_strip), 0)));
			return 0;
		}
		LRESULT result = 0;
		for (const auto& tab : m_tabs) {
			if (tab->notify(header, result))
				return result;
		}
		break;
	}

	case DM_GETDEFID:
		// IsDialogMessage asks this when Enter is pressed
		return MAKELRESULT(IDOK, DC_HASDEFID);

	case WM_TIMER:
		if (wp == refresh_timer) {
			refresh();
			return 0;
		}
		break;

	case WM_SIZE:
		layout();
		return 0;

	case WM_GETMINMAXINFO: {
		auto* info = reinterpret_cast<MINMAXINFO*>(lp);
		RECT frame = {0, 0, dpi_scale(hwnd, min_width), dpi_scale(hwnd, min_height)};
		AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongW(hwnd, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(hwnd, GWL_EXSTYLE)), GetDpiForWindow(hwnd));
		info->ptMinTrackSize = {frame.right - frame.left, frame.bottom - frame.top};
		return 0;
	}

	case WM_CLOSE:
		DestroyWindow(hwnd);
		return 0;

	case WM_DPICHANGED:
		move_to_dpi_rect(hwnd, lp);
		update_fonts();
		layout();
		return 0;

	case WM_NCDESTROY: {
		// Nothing of this object is used after the callback, which may destroy it
		LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
		m_hwnd = nullptr;
		auto closed = std::move(m_closed);
		if (closed)
			closed();
		return result;
	}
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

}
