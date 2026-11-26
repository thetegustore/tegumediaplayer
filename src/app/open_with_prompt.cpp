#include "app/open_with_prompt.hpp"

#include "app/owned_window.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "ui_strings.hpp"

#include <algorithm>

namespace tegu {

namespace {

constexpr wchar_t class_name[] = L"tegu_open_with_prompt";

// Sizes in pixels at 96 DPI
constexpr int client_width = 420;
constexpr int client_height = 300;
constexpr int margin = 12;
constexpr int heading_height = 30;
constexpr int line_height = 20;
constexpr int button_width = 88;
constexpr int button_height = 26;

}

open_with_prompt::~open_with_prompt() {
	// Destroying the object isn't the user answering
	m_answered = nullptr;
	if (m_hwnd)
		DestroyWindow(m_hwnd);
	if (m_font)
		DeleteObject(m_font);
	if (m_heading_font)
		DeleteObject(m_heading_font);
}

bool open_with_prompt::create(HINSTANCE instance, HWND owner, const std::wstring& file_name, std::vector<handler> handlers, std::function<void(std::optional<answer>)> answered) {
	m_handlers = std::move(handlers);
	m_answered = std::move(answered);

	namespace s = str::open_with_prompt;
	register_owned_window_class(instance, class_name, member_window_proc<open_with_prompt, &open_with_prompt::handle>);
	m_hwnd = create_owned_window(instance, owner, class_name, ui_string(s::title).data(), {client_width, client_height}, this);
	if (!m_hwnd)
		return false;

	auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style, int id) {
		return CreateWindowExW(ex_style, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(intptr_t(id)), instance, nullptr);
	};
	m_heading = child(L"STATIC", ui_string(s::heading).data(), SS_LEFT | SS_NOPREFIX, 0, 0);
	m_file = child(L"STATIC", file_name.c_str(), SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, 0, 0);
	m_list = child(L"LISTBOX", nullptr, WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE, list_id);
	m_always = child(L"BUTTON", ui_string(s::always).data(), WS_TABSTOP, 0, always_id);
	m_once = child(L"BUTTON", ui_string(s::just_once).data(), WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK);
	m_cancel = child(L"BUTTON", ui_string(s::cancel).data(), WS_TABSTOP, 0, IDCANCEL);
	if (!m_heading || !m_file || !m_list || !m_always || !m_once || !m_cancel)
		return false;

	for (const handler& h : m_handlers)
		SendMessageW(m_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(h.name.c_str()));
	SendMessageW(m_list, LB_SETCURSEL, 0, 0);

	update_fonts();
	layout();
	return true;
}

void open_with_prompt::show() {
	show_owned_window(m_hwnd, m_list);
}

void open_with_prompt::finish(std::optional<answer> result) {
	auto answered = std::move(m_answered);
	HWND hwnd = m_hwnd;
	if (answered)
		answered(std::move(result));
	DestroyWindow(hwnd);
}

void open_with_prompt::update_fonts() {
	if (m_font)
		DeleteObject(m_font);
	if (m_heading_font)
		DeleteObject(m_heading_font);
	UINT dpi = GetDpiForWindow(m_hwnd);
	m_font = create_message_font(dpi);
	m_heading_font = create_message_font(dpi, 130, FW_SEMIBOLD);
	for (HWND c : {m_file, m_list, m_always, m_once, m_cancel})
		SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
	SendMessageW(m_heading, WM_SETFONT, reinterpret_cast<WPARAM>(m_heading_font), TRUE);
}

void open_with_prompt::layout() {
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };
	auto place = [](HWND c, int x, int y, int w, int h) { SetWindowPos(c, nullptr, x, y, std::max(0, w), std::max(0, h), SWP_NOZORDER | SWP_NOACTIVATE); };

	// The question and the file at the top, the buttons in the bottom right corner, and the list
	// between them
	int width = client.right - 2 * px(margin);
	place(m_heading, px(margin), px(margin), width, px(heading_height));
	place(m_file, px(margin), px(margin) + px(heading_height), width, px(line_height));
	int button_top = client.bottom - px(margin) - px(button_height);
	int x = client.right - px(margin) - px(button_width);
	place(m_cancel, x, button_top, px(button_width), px(button_height));
	x -= px(margin / 2) + px(button_width);
	place(m_once, x, button_top, px(button_width), px(button_height));
	x -= px(margin / 2) + px(button_width);
	place(m_always, x, button_top, px(button_width), px(button_height));
	int list_top = px(margin) + px(heading_height) + px(line_height) + px(margin / 2);
	place(m_list, px(margin), list_top, width, button_top - px(margin) - list_top);
}

LRESULT open_with_prompt::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (LRESULT themed; m_theme.handle(hwnd, msg, wp, lp, themed))
		return themed;

	auto chosen = [&](bool always) {
		LRESULT index = SendMessageW(m_list, LB_GETCURSEL, 0, 0);
		if (index == LB_ERR || size_t(index) >= m_handlers.size())
			return;
		finish(answer{m_handlers[size_t(index)].id, always});
	};

	switch (msg) {
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case IDOK:
			chosen(false);
			return 0;
		case always_id:
			chosen(true);
			return 0;
		case IDCANCEL:
			finish(std::nullopt);
			return 0;
		case list_id:
			if (HIWORD(wp) == LBN_DBLCLK) {
				chosen(false);
				return 0;
			}
			break;
		}
		break;

	case DM_GETDEFID:
		// IsDialogMessage asks this when Enter is pressed
		return MAKELRESULT(IDOK, DC_HASDEFID);

	case WM_CLOSE:
		finish(std::nullopt);
		return 0;

	case WM_DPICHANGED:
		move_to_dpi_rect(hwnd, lp);
		update_fonts();
		layout();
		return 0;

	case WM_NCDESTROY:
		m_hwnd = nullptr;
		break;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

std::optional<open_with_prompt::answer> ask_open_with(HINSTANCE instance, HWND owner, const std::wstring& file_name, std::vector<open_with_prompt::handler> handlers, bool dark) {
	std::optional<open_with_prompt::answer> result;
	bool done = false;
	open_with_prompt prompt;

	// The owner comes back before the prompt goes, so Windows gives it the focus rather than
	// another program
	auto answered = [&](std::optional<open_with_prompt::answer> a) {
		result = std::move(a);
		done = true;
		EnableWindow(owner, TRUE);
	};
	if (!prompt.create(instance, owner, file_name, std::move(handlers), answered))
		return std::nullopt;
	prompt.apply_theme(dark);
	EnableWindow(owner, FALSE);
	prompt.show();

	MSG msg;
	while (!done) {
		BOOL got = GetMessageW(&msg, nullptr, 0, 0);
		if (got <= 0) {
			// The app is quitting, so the outer loop must see the quit too
			if (got == 0)
				PostQuitMessage(int(msg.wParam));
			break;
		}
		if (prompt.hwnd() && IsDialogMessageW(prompt.hwnd(), &msg))
			continue;
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	EnableWindow(owner, TRUE);
	return result;
}

}
