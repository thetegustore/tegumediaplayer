#include "app/about/about_window.hpp"

#include "app/owned_window.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "resource.h"
#include "ui_strings.hpp"
#include "util/line_ends.hpp"
#include "util/resource_text.hpp"
#include "version.hpp"

#include <algorithm>
#include <string>

namespace tegu {

namespace {

constexpr wchar_t class_name[] = L"tegu_about_window";

// Sizes in pixels at 96 DPI
constexpr int client_width = 800;
constexpr int client_height = 500;
constexpr int margin = 12;
constexpr int icon_size = 64;
constexpr int name_height = 32;
constexpr int line_height = 20;
constexpr int list_width = 160;
constexpr int button_width = 88;
constexpr int button_height = 26;

// What the license box shows for the library
std::wstring license_page(HINSTANCE instance, const third_party_library& library) {
	std::wstring text = library.name + (library.version.empty() ? L"" : L" " + library.version) + L"\r\n" + library.license + L"\r\n\r\n";
	return text + with_crlf(resource_text(instance, library.license_resource));
}

}

about_window::~about_window() {
	// Destroying the object isn't the user closing the window
	m_closed = nullptr;
	if (m_hwnd)
		DestroyWindow(m_hwnd);
	if (m_font)
		DeleteObject(m_font);
	if (m_name_font)
		DeleteObject(m_name_font);
	if (m_license_font)
		DeleteObject(m_license_font);
	if (m_icon)
		DestroyIcon(m_icon);
}

bool about_window::create(HINSTANCE instance, HWND owner, std::function<void()> closed) {
	m_instance = instance;
	m_closed = std::move(closed);
	m_libraries = third_party_libraries();

	namespace s = str::about_window;
	register_owned_window_class(instance, class_name, member_window_proc<about_window, &about_window::handle>);
	m_hwnd = create_owned_window(instance, owner, class_name, ui_string(s::title).data(), {client_width, client_height}, this);
	if (!m_hwnd)
		return false;

	auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style, int id) {
		return CreateWindowExW(ex_style, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(intptr_t(id)), instance, nullptr);
	};
	m_name = child(L"STATIC", ui_string(str::common::app_name).data(), SS_LEFT | SS_NOPREFIX, 0, 0);
	m_version = child(L"STATIC", format_ui_string(s::version, std::wstring_view(L"" TEGU_VERSION_STRING)).c_str(), SS_LEFT | SS_NOPREFIX, 0, version_id);
	m_list_label = child(L"STATIC", ui_string(s::third_party_libraries).data(), SS_LEFT | SS_NOPREFIX, 0, 0);
	m_list = child(L"LISTBOX", nullptr, WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE, library_list_id);
	// The window is made wide enough for the license texts' own lines, and wraps only what a narrow
	// monitor doesn't fit
	m_license = child(L"EDIT", nullptr, WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, WS_EX_CLIENTEDGE, license_text_id);
	m_close = child(L"BUTTON", ui_string(s::close).data(), WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK);
	if (!m_name || !m_version || !m_list_label || !m_list || !m_license || !m_close)
		return false;

	for (const third_party_library& library : m_libraries)
		SendMessageW(m_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(library.name.c_str()));

	update_fonts();
	layout();
	fit_to_licenses();
	select_library(0);
	return true;
}

void about_window::fit_to_licenses() {
	// The longest line of any library's page, in the license box's font
	HDC dc = GetDC(m_license);
	HGDIOBJ old_font = SelectObject(dc, m_license_font);
	int widest = 0;
	for (const third_party_library& library : m_libraries) {
		std::wstring page = license_page(m_instance, library);
		for (size_t start = 0; start < page.size();) {
			size_t end = page.find(L"\r\n", start);
			if (end == std::wstring::npos)
				end = page.size();
			SIZE size = {};
			GetTextExtentPoint32W(dc, page.data() + start, int(end - start), &size);
			widest = std::max(widest, int(size.cx));
			start = end + 2;
		}
	}
	SelectObject(dc, old_font);
	ReleaseDC(m_license, dc);

	// The box's border, scroll bar and margins around the text
	RECT box, text;
	GetWindowRect(m_license, &box);
	SendMessageW(m_license, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&text));
	int around = (box.right - box.left) - (text.right - text.left);
	int fitting_width = dpi_scale(m_hwnd, margin) + dpi_scale(m_hwnd, list_width) + dpi_scale(m_hwnd, margin) + widest + around + dpi_scale(m_hwnd, margin);

	// Centered where it is, and within the monitor's work area
	RECT client;
	GetClientRect(m_hwnd, &client);
	RECT frame = {0, 0, fitting_width, client.bottom};
	AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongW(m_hwnd, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(m_hwnd, GWL_EXSTYLE)), GetDpiForWindow(m_hwnd));
	MONITORINFO monitor = {sizeof(monitor)};
	GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
	const RECT& work = monitor.rcWork;
	RECT now;
	GetWindowRect(m_hwnd, &now);
	int width = std::min(int(frame.right - frame.left), int(work.right - work.left));
	int x = std::clamp(int(now.left + now.right - width) / 2, int(work.left), int(work.right) - width);
	SetWindowPos(m_hwnd, nullptr, x, now.top, width, now.bottom - now.top, SWP_NOZORDER | SWP_NOACTIVATE);
	layout();
}

void about_window::show() {
	show_owned_window(m_hwnd, m_close);
}

void about_window::select_library(size_t index) {
	if (index >= m_libraries.size())
		return;
	SetWindowTextW(m_license, license_page(m_instance, m_libraries[index]).c_str());
	SendMessageW(m_list, LB_SETCURSEL, index, 0);
}

void about_window::update_fonts() {
	if (m_font)
		DeleteObject(m_font);
	if (m_name_font)
		DeleteObject(m_name_font);
	if (m_license_font)
		DeleteObject(m_license_font);
	if (m_icon)
		DestroyIcon(m_icon);
	UINT dpi = GetDpiForWindow(m_hwnd);
	m_font = create_message_font(dpi);
	m_name_font = create_message_font(dpi, 150, FW_SEMIBOLD);
	m_license_font = create_monospace_font(dpi);
	for (HWND c : {m_version, m_list_label, m_list, m_close})
		SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
	SendMessageW(m_name, WM_SETFONT, reinterpret_cast<WPARAM>(m_name_font), TRUE);
	SendMessageW(m_license, WM_SETFONT, reinterpret_cast<WPARAM>(m_license_font), TRUE);

	int size = dpi_scale(m_hwnd, icon_size);
	m_icon = static_cast<HICON>(LoadImageW(m_instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
}

void about_window::layout() {
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };
	auto place = [](HWND c, int x, int y, int w, int h) { SetWindowPos(c, nullptr, x, y, std::max(0, w), std::max(0, h), SWP_NOZORDER | SWP_NOACTIVATE); };

	// The icon in the top left corner, with the name and version beside it
	int text_left = px(margin) + px(icon_size) + px(margin);
	int text_width = client.right - px(margin) - text_left;
	place(m_name, text_left, px(margin) + px(4), text_width, px(name_height));
	place(m_version, text_left, px(margin) + px(4) + px(name_height), text_width, px(line_height));

	// The libraries down the left, the license text beside them, and Close in the bottom right corner
	int button_top = client.bottom - px(margin) - px(button_height);
	place(m_close, client.right - px(margin) - px(button_width), button_top, px(button_width), px(button_height));
	int label_top = px(margin) + px(icon_size) + px(margin);
	place(m_list_label, px(margin), label_top, client.right - 2 * px(margin), px(line_height));
	int lists_top = label_top + px(line_height);
	int lists_height = button_top - px(margin) - lists_top;
	place(m_list, px(margin), lists_top, px(list_width), lists_height);
	int license_left = px(margin) + px(list_width) + px(margin);
	place(m_license, license_left, lists_top, client.right - px(margin) - license_left, lists_height);
}

void about_window::paint(HDC dc) {
	if (!m_icon)
		return;
	int size = dpi_scale(m_hwnd, icon_size);
	DrawIconEx(dc, dpi_scale(m_hwnd, margin), dpi_scale(m_hwnd, margin), m_icon, size, size, 0, nullptr, DI_NORMAL);
}

LRESULT about_window::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (LRESULT themed; m_theme.handle(hwnd, msg, wp, lp, themed))
		return themed;

	switch (msg) {
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case library_list_id:
			if (HIWORD(wp) == LBN_SELCHANGE) {
				LRESULT index = SendMessageW(m_list, LB_GETCURSEL, 0, 0);
				if (index != LB_ERR)
					select_library(size_t(index));
				return 0;
			}
			break;
		case IDOK:
		case IDCANCEL:
			DestroyWindow(hwnd);
			return 0;
		}
		break;

	case DM_GETDEFID:
		// IsDialogMessage asks this when Enter is pressed
		return MAKELRESULT(IDOK, DC_HASDEFID);

	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(hwnd, &ps);
		paint(dc);
		EndPaint(hwnd, &ps);
		return 0;
	}

	case WM_PRINTCLIENT:
		paint(reinterpret_cast<HDC>(wp));
		return 0;

	case WM_CLOSE:
		DestroyWindow(hwnd);
		return 0;

	case WM_DPICHANGED:
		move_to_dpi_rect(hwnd, lp);
		update_fonts();
		layout();
		fit_to_licenses();
		InvalidateRect(hwnd, nullptr, TRUE);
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
