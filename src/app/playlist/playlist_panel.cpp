// The playlist panel's controls, layout and input. playlist_panel_paint.cpp draws it.

#include "app/playlist/playlist_panel.hpp"

#include "app/file_dialog.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "ui_strings.hpp"
#include "util/file_uri.hpp"
#include "util/time_text.hpp"

#include <commctrl.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace tegu {

namespace {

constexpr wchar_t class_name[] = L"tegu_playlist_panel";

// Sizes in pixels at 96 DPI
constexpr int edge_width = 5; // the left edge that drags the width
constexpr int padding = 4;
constexpr int button_width = 32;
constexpr int button_height = 25;
constexpr int button_gap = 2;
constexpr int length_padding = 12; // around the longest length text

// The context menu's items
enum menu_item : UINT { menu_play = 1, menu_remove, menu_move_up, menu_move_down, menu_add_files, menu_add_folder, menu_save, menu_clear };

// The buttons in the order of m_buttons, with their names
struct button_info {
	int id;
	string_id name;
};
constexpr button_info button_infos[] = {
	{playlist_panel::add_id, str::playlist_panel::add_files_button},
	{playlist_panel::remove_id, str::playlist_panel::remove_button},
	{playlist_panel::move_up_id, str::playlist_panel::move_up_button},
	{playlist_panel::move_down_id, str::playlist_panel::move_down_button},
};

// The columns the user can turn on after the title, in the order they show
struct column_kind {
	std::string_view id;
	string_id name;
	int width; // pixels at 96 DPI, or 0 to fit the longest length
	bool right_aligned;
};
constexpr column_kind column_kinds[] = {
	{"file_name", str::playlist_panel::file_name_column, 160, false},
	{"path", str::playlist_panel::path_column, 260, false},
	{"length", str::playlist_panel::length_column, 0, true},
};

const column_kind* find_column_kind(std::string_view id) {
	for (const column_kind& kind : column_kinds) {
		if (kind.id == id)
			return &kind;
	}
	return nullptr;
}

// What the column shows for the item. A URL has no file name.
std::wstring column_text(const playlist_item& item, std::string_view id) {
	if (id == "file_name")
		return has_uri_scheme(item.location) ? std::wstring() : std::filesystem::path(item.location).filename().wstring();
	if (id == "path")
		return item.location;
	if (id == "length" && item.duration)
		return format_time(std::floor(*item.duration), *item.duration >= 3600);
	return {};
}

}

playlist_panel::~playlist_panel() {
	if (m_tooltip)
		DestroyWindow(m_tooltip);
	if (m_font)
		DeleteObject(m_font);
	if (m_bold_font)
		DeleteObject(m_bold_font);
}

bool playlist_panel::create(HINSTANCE instance, HWND parent, const playlist& items, callbacks cb) {
	m_items = &items;
	m_cb = std::move(cb);

	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = member_window_proc<playlist_panel, &playlist_panel::handle>;
	wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = class_name;
	RegisterClassExW(&wc);

	m_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES | WS_EX_CONTROLPARENT, class_name, nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, nullptr, instance, this);
	if (!m_hwnd)
		return false;

	INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
	InitCommonControlsEx(&controls);
	m_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
		0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(INT_PTR(list_id)), instance, nullptr);
	if (!m_list)
		return false;
	ListView_SetExtendedListViewStyle(m_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
	SetWindowSubclass(m_list, list_proc, 0, reinterpret_cast<DWORD_PTR>(this));
	m_columns = {{"length"}};
	make_columns();

	// The buttons show icons, which custom drawing paints over them, and their names in tooltips
	m_tooltip = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, m_hwnd, nullptr, instance, nullptr);
	for (size_t i = 0; i < std::size(m_buttons); i++) {
		m_buttons[i] = CreateWindowExW(0, WC_BUTTONW, nullptr, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, m_hwnd,
			reinterpret_cast<HMENU>(INT_PTR(button_infos[i].id)), instance, nullptr);
		TTTOOLINFOW tool = {sizeof(tool)};
		tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
		tool.hwnd = m_hwnd;
		tool.uId = reinterpret_cast<UINT_PTR>(m_buttons[i]);
		tool.lpszText = const_cast<wchar_t*>(ui_string(button_infos[i].name).data());
		SendMessageW(m_tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
	}

	update_font();
	refresh();
	return true;
}

void playlist_panel::set_width_96(int width) {
	m_width = std::max(width, min_width);
}

int playlist_panel::width() const {
	return dpi_scale(m_hwnd, m_width);
}

void playlist_panel::set_columns(std::vector<playlist_column> columns) {
	m_columns.clear();
	for (const column_kind& kind : column_kinds) {
		auto given = std::find_if(columns.begin(), columns.end(), [&](const playlist_column& c) { return c.id == kind.id; });
		if (given != columns.end())
			m_columns.push_back({std::string(kind.id), std::max(given->width, 0)});
	}
	make_columns();
}

void playlist_panel::make_columns() {
	SendMessageW(m_list, WM_SETREDRAW, FALSE, 0);
	while (ListView_DeleteColumn(m_list, 0)) {
	}
	LVCOLUMNW column = {};
	column.mask = LVCF_FMT | LVCF_TEXT;
	column.fmt = LVCFMT_LEFT;
	column.pszText = const_cast<wchar_t*>(ui_string(str::playlist_panel::title_column).data());
	ListView_InsertColumn(m_list, 0, &column);
	for (size_t i = 0; i < m_columns.size(); i++) {
		const column_kind* kind = find_column_kind(m_columns[i].id);
		column.fmt = kind->right_aligned ? LVCFMT_RIGHT : LVCFMT_LEFT;
		column.pszText = const_cast<wchar_t*>(ui_string(kind->name).data());
		ListView_InsertColumn(m_list, int(i) + 1, &column);
	}
	SendMessageW(m_list, WM_SETREDRAW, TRUE, 0);
	layout();
	InvalidateRect(m_list, nullptr, TRUE);
}

// A column the user widened keeps its width, and the title takes the rest
void playlist_panel::column_resized(int column) {
	if (column > 0 && size_t(column) <= m_columns.size())
		m_columns[size_t(column) - 1].width = MulDiv(ListView_GetColumnWidth(m_list, column), 96, int(GetDpiForWindow(m_hwnd)));
	layout();
}

void playlist_panel::show_column_menu(POINT screen) {
	HMENU menu = CreatePopupMenu();
	for (size_t i = 0; i < std::size(column_kinds); i++) {
		bool shown = std::any_of(m_columns.begin(), m_columns.end(), [&](const playlist_column& c) { return c.id == column_kinds[i].id; });
		AppendMenuW(menu, MF_STRING | (shown ? MF_CHECKED : MF_UNCHECKED), UINT(i) + 1, ui_string(column_kinds[i].name).data());
	}
	UINT chosen = UINT(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, m_hwnd, nullptr));
	DestroyMenu(menu);
	if (chosen == 0 || chosen > std::size(column_kinds))
		return;

	std::vector<playlist_column> columns = m_columns;
	std::string_view id = column_kinds[chosen - 1].id;
	auto shown = std::find_if(columns.begin(), columns.end(), [&](const playlist_column& c) { return c.id == id; });
	if (shown != columns.end())
		columns.erase(shown);
	else
		columns.push_back({std::string(id)});
	set_columns(std::move(columns));
}

void playlist_panel::refresh() {
	ListView_SetItemCountEx(m_list, int(m_items->size()), LVSICF_NOSCROLL);
	layout();
	InvalidateRect(m_list, nullptr, FALSE);
	update_buttons();
}

void playlist_panel::select(size_t first, size_t count) {
	ListView_SetItemState(m_list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
	for (size_t i = first; i < first + count && i < m_items->size(); i++)
		ListView_SetItemState(m_list, int(i), LVIS_SELECTED | (i == first ? LVIS_FOCUSED : 0), LVIS_SELECTED | LVIS_FOCUSED);
	if (first < m_items->size()) {
		ListView_SetSelectionMark(m_list, int(first));
		ListView_EnsureVisible(m_list, int(first), FALSE);
	}
	update_buttons();
}

std::vector<size_t> playlist_panel::selected() const {
	std::vector<size_t> indices;
	for (int i = -1; (i = ListView_GetNextItem(m_list, i, LVNI_SELECTED)) >= 0;)
		indices.push_back(size_t(i));
	return indices;
}

void playlist_panel::apply_theme(bool dark) {
	m_theme.apply(m_hwnd, dark);
	SetWindowTheme(m_tooltip, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
	RedrawWindow(m_hwnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void playlist_panel::dpi_changed() {
	update_font();
	layout();
}

bool playlist_panel::contains(HWND window) const {
	return window && (window == m_hwnd || IsChild(m_hwnd, window));
}

void playlist_panel::update_font() {
	if (m_font)
		DeleteObject(m_font);
	if (m_bold_font)
		DeleteObject(m_bold_font);
	UINT dpi = GetDpiForWindow(m_hwnd);
	m_font = create_message_font(dpi);
	m_bold_font = create_message_font(dpi, 100, FW_BOLD);
	SendMessageW(m_list, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
	SendMessageW(m_tooltip, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
}

void playlist_panel::layout() {
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };

	// The buttons in a row at the bottom, and the list above them
	int left = px(edge_width);
	int pad = px(padding);
	int button_top = std::max(0L, client.bottom - pad - px(button_height));
	int x = left;
	for (HWND button : m_buttons) {
		SetWindowPos(button, nullptr, x, button_top, px(button_width), px(button_height), SWP_NOZORDER | SWP_NOACTIVATE);
		x += px(button_width) + px(button_gap);
	}
	SetWindowPos(m_list, nullptr, left, pad, std::max(0L, client.right - pad - left), std::max(0, button_top - pad - pad), SWP_NOZORDER | SWP_NOACTIVATE);

	// Each column after the title takes its width, a length column of its own width the longest
	// length's, and the title the rest
	HDC dc = GetDC(m_list);
	HGDIOBJ old_font = SelectObject(dc, m_bold_font);
	SIZE text = {};
	GetTextExtentPoint32W(dc, L"00:00:00", 8, &text);
	SelectObject(dc, old_font);
	ReleaseDC(m_list, dc);
	RECT list_client;
	GetClientRect(m_list, &list_client);
	m_laying_out = true;
	int others = 0;
	for (size_t i = 0; i < m_columns.size(); i++) {
		int width = m_columns[i].width > 0 ? m_columns[i].width : find_column_kind(m_columns[i].id)->width;
		int pixels = width > 0 ? px(width) : text.cx + px(length_padding);
		ListView_SetColumnWidth(m_list, int(i) + 1, pixels);
		others += pixels;
	}
	ListView_SetColumnWidth(m_list, 0, std::max(0, int(list_client.right) - others));
	m_laying_out = false;
}

void playlist_panel::update_buttons() {
	std::vector<size_t> chosen = selected();
	EnableWindow(m_buttons[1], !chosen.empty());
	EnableWindow(m_buttons[2], !chosen.empty() && chosen.front() > 0);
	EnableWindow(m_buttons[3], !chosen.empty() && chosen.back() + 1 < m_items->size());
}

void playlist_panel::add_files() {
	std::vector<std::wstring> files = pick_media_files(GetAncestor(m_hwnd, GA_ROOT));
	if (!files.empty() && m_cb.add)
		m_cb.add(std::vector<std::filesystem::path>(files.begin(), files.end()));
}

void playlist_panel::remove_selected() {
	std::vector<size_t> chosen = selected();
	if (chosen.empty() || !m_cb.remove)
		return;
	size_t first = chosen.front();
	m_cb.remove(chosen);
	if (!m_items->empty())
		select(std::min(first, m_items->size() - 1), 1);
}

// Up moves the chosen items to stand together before the item above the first of them, and down
// after the item below the last
void playlist_panel::move_selected(int direction) {
	std::vector<size_t> chosen = selected();
	if (chosen.empty())
		return;
	if (direction < 0 && chosen.front() > 0)
		move_to(chosen.front() - 1);
	else if (direction > 0 && chosen.back() + 1 < m_items->size())
		move_to(chosen.back() + 2);
}

void playlist_panel::move_to(size_t to) {
	std::vector<size_t> chosen = selected();
	if (chosen.empty() || !m_cb.move)
		return;
	size_t count = chosen.size();
	size_t first = m_cb.move(std::move(chosen), to);
	select(first, count);
}

void playlist_panel::play_focused() {
	int focused = ListView_GetNextItem(m_list, -1, LVNI_FOCUSED);
	if (focused >= 0 && size_t(focused) < m_items->size() && m_cb.play)
		m_cb.play(size_t(focused));
}

bool playlist_panel::on_edge(POINT client) const {
	return client.x >= 0 && client.x < dpi_scale(m_hwnd, edge_width);
}

std::optional<size_t> playlist_panel::drop_index(POINT pt) const {
	size_t count = m_items->size();
	LVHITTESTINFO hit = {};
	hit.pt = pt;
	int item = ListView_HitTest(m_list, &hit);
	if (item >= 0) {
		RECT r;
		ListView_GetItemRect(m_list, item, &r, LVIR_BOUNDS);
		return size_t(item) + (pt.y >= (r.top + r.bottom) / 2 ? 1 : 0);
	}
	if (count == 0)
		return 0;
	if (pt.y < 0)
		return size_t(std::max(0, ListView_GetTopIndex(m_list)));
	return count;
}

void playlist_panel::show_menu(POINT screen) {
	std::vector<size_t> chosen = selected();
	int focused = ListView_GetNextItem(m_list, -1, LVNI_FOCUSED);
	bool any = !chosen.empty();

	// From the keyboard, the menu opens at the focused item
	if (screen.x == -1 && screen.y == -1) {
		RECT r = {};
		if (focused >= 0)
			ListView_GetItemRect(m_list, focused, &r, LVIR_LABEL);
		screen = {r.left, r.bottom};
		ClientToScreen(m_list, &screen);
	}

	HMENU menu = CreatePopupMenu();
	auto add = [&](UINT id, string_id text, bool usable) { AppendMenuW(menu, MF_STRING | (usable ? MF_ENABLED : MF_GRAYED), id, ui_string(text).data()); };
	namespace s = str::playlist_panel;
	add(menu_play, s::play_item, focused >= 0 && any);
	add(menu_remove, s::remove_item, any);
	add(menu_move_up, s::move_up_item, any && chosen.front() > 0);
	add(menu_move_down, s::move_down_item, any && chosen.back() + 1 < m_items->size());
	AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
	add(menu_add_files, s::add_files_item, true);
	add(menu_add_folder, s::add_folder_item, true);
	AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
	add(menu_save, s::save_item, !m_items->empty());
	add(menu_clear, s::clear_item, !m_items->empty());
	UINT chosen_item = UINT(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, m_hwnd, nullptr));
	DestroyMenu(menu);

	switch (chosen_item) {
	case menu_play:
		play_focused();
		break;
	case menu_remove:
		remove_selected();
		break;
	case menu_move_up:
		move_selected(-1);
		break;
	case menu_move_down:
		move_selected(1);
		break;
	case menu_add_files:
		add_files();
		break;
	case menu_add_folder:
		if (std::optional<std::wstring> folder = pick_folder(GetAncestor(m_hwnd, GA_ROOT)); folder && m_cb.add)
			m_cb.add({std::filesystem::path(*folder)});
		break;
	case menu_save:
		if (m_cb.save)
			m_cb.save();
		break;
	case menu_clear:
		if (m_cb.clear)
			m_cb.clear();
		break;
	}
}

bool playlist_panel::list_key(WPARAM key) {
	bool ctrl = GetKeyState(VK_CONTROL) < 0;
	switch (key) {
	case VK_RETURN:
		play_focused();
		return true;
	case VK_DELETE:
		remove_selected();
		return true;
	case VK_ESCAPE:
		if (m_cb.leave)
			m_cb.leave();
		return true;
	case 'A':
		if (!ctrl)
			return false;
		ListView_SetItemState(m_list, -1, LVIS_SELECTED, LVIS_SELECTED);
		return true;
	default:
		return false;
	}
}

LRESULT CALLBACK playlist_panel::list_proc(HWND list, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
	auto* panel = reinterpret_cast<playlist_panel*>(ref);
	switch (msg) {
	case WM_KEYDOWN:
		if (panel->list_key(wp))
			return 0;
		break;
	case WM_SYSKEYDOWN:
		if (wp == VK_UP || wp == VK_DOWN) {
			panel->move_selected(wp == VK_UP ? -1 : 1);
			return 0;
		}
		break;
	case WM_CHAR:
		// The list view beeps at these, which the keys above already acted on
		if (wp == L'\r' || wp == 0x1B || wp == 0x01)
			return 0;
		break;
	case WM_SYSCHAR:
		if (wp == VK_UP || wp == VK_DOWN)
			return 0;
		break;
	case WM_NCDESTROY:
		RemoveWindowSubclass(list, list_proc, id);
		break;
	}
	return DefSubclassProc(list, msg, wp, lp);
}

LRESULT playlist_panel::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
	case WM_NCCREATE:
		// Layout during creation already needs the handle
		m_hwnd = hwnd;
		break;

	case WM_SIZE:
		layout();
		return 0;

	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(hwnd, &ps);
		paint(dc);
		EndPaint(hwnd, &ps);
		return 0;
	}

	case WM_COMMAND:
		if (HIWORD(wp) == BN_CLICKED) {
			switch (LOWORD(wp)) {
			case add_id:
				add_files();
				break;
			case remove_id:
				remove_selected();
				break;
			case move_up_id:
				move_selected(-1);
				break;
			case move_down_id:
				move_selected(1);
				break;
			default:
				return 0;
			}
			// The keyboard stays on the list rather than on a button
			SetFocus(m_list);
			return 0;
		}
		break;

	case WM_NOTIFY: {
		auto& header = *reinterpret_cast<NMHDR*>(lp);
		// The list passes on its header's notifications
		if (header.hwndFrom == ListView_GetHeader(m_list)) {
			auto& column = reinterpret_cast<NMHEADERW&>(header);
			switch (header.code) {
			case HDN_BEGINTRACKW:
				// The title takes the width the other columns leave
				return column.iItem == 0 ? TRUE : FALSE;
			case HDN_ITEMCHANGEDW:
				if (!m_laying_out && column.pitem && (column.pitem->mask & HDI_WIDTH))
					column_resized(column.iItem);
				return 0;
			}
			break;
		}
		if (header.hwndFrom == m_list) {
			switch (header.code) {
			case NM_CUSTOMDRAW:
				return draw_list(reinterpret_cast<NMLVCUSTOMDRAW&>(header));
			case LVN_GETDISPINFOW: {
				LVITEMW& item = reinterpret_cast<NMLVDISPINFOW&>(header).item;
				if (!(item.mask & LVIF_TEXT) || item.iItem < 0 || size_t(item.iItem) >= m_items->size() || item.cchTextMax <= 0)
					return 0;
				const playlist_item& entry = (*m_items)[size_t(item.iItem)];
				std::wstring text;
				if (item.iSubItem == 0)
					text = display_name(entry);
				else if (size_t(item.iSubItem) <= m_columns.size())
					text = column_text(entry, m_columns[size_t(item.iSubItem) - 1].id);
				size_t length = std::min(text.size(), size_t(item.cchTextMax - 1));
				std::copy_n(text.c_str(), length, item.pszText);
				item.pszText[length] = L'\0';
				return 0;
			}
			case NM_DBLCLK: {
				int index = reinterpret_cast<NMITEMACTIVATE&>(header).iItem;
				if (index >= 0 && size_t(index) < m_items->size() && m_cb.play)
					m_cb.play(size_t(index));
				return 0;
			}
			case LVN_ITEMCHANGED:
			case LVN_ODSTATECHANGED:
				update_buttons();
				return 0;
			case LVN_BEGINDRAG:
				m_dragging = true;
				m_drop_index.reset();
				SetCapture(m_hwnd);
				return 0;
			}
			break;
		}
		if (header.code == NM_CUSTOMDRAW && std::find(std::begin(m_buttons), std::end(m_buttons), header.hwndFrom) != std::end(m_buttons))
			return draw_button(reinterpret_cast<NMCUSTOMDRAW&>(header));
		break;
	}

	case WM_CONTEXTMENU:
		if (reinterpret_cast<HWND>(wp) == m_list) {
			// On the header, the menu chooses the columns
			POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
			RECT header_rect;
			GetWindowRect(ListView_GetHeader(m_list), &header_rect);
			if (PtInRect(&header_rect, pt))
				show_column_menu(pt);
			else
				show_menu(pt);
			return 0;
		}
		break;

	case WM_DROPFILES: {
		auto drop = reinterpret_cast<HDROP>(wp);
		std::vector<std::filesystem::path> paths;
		UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
		for (UINT i = 0; i < count; i++) {
			std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
			DragQueryFileW(drop, i, path.data(), UINT(path.size() + 1));
			if (!path.empty())
				paths.emplace_back(std::move(path));
		}
		DragFinish(drop);
		if (!paths.empty() && m_cb.add)
			m_cb.add(std::move(paths));
		return 0;
	}

	case WM_SETCURSOR:
		if (LOWORD(lp) == HTCLIENT && reinterpret_cast<HWND>(wp) == hwnd) {
			POINT pt;
			GetCursorPos(&pt);
			ScreenToClient(hwnd, &pt);
			if (on_edge(pt)) {
				SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
				return TRUE;
			}
		}
		break;

	case WM_LBUTTONDOWN: {
		POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
		if (!on_edge(pt))
			break;
		m_resizing = true;
		m_resize_offset = pt.x;
		SetCapture(hwnd);
		return 0;
	}

	case WM_MOUSEMOVE: {
		POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
		if (m_resizing) {
			// The right edge stays where it is, and the left edge follows the pointer
			HWND parent = GetParent(hwnd);
			RECT r;
			GetWindowRect(hwnd, &r);
			MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&r), 2);
			POINT in_parent = pt;
			MapWindowPoints(hwnd, parent, &in_parent, 1);
			int pixels = r.right - (in_parent.x - m_resize_offset);
			set_width_96(MulDiv(pixels, 96, int(GetDpiForWindow(hwnd))));
			if (m_cb.width_changed)
				m_cb.width_changed();
			return 0;
		}
		if (m_dragging) {
			MapWindowPoints(hwnd, m_list, &pt, 1);
			RECT list_client;
			GetClientRect(m_list, &list_client);
			// Past the top or the bottom, the list scrolls
			if (pt.y < 0 || pt.y >= list_client.bottom) {
				RECT item = {};
				ListView_GetItemRect(m_list, 0, &item, LVIR_BOUNDS);
				ListView_Scroll(m_list, 0, pt.y < 0 ? -(item.bottom - item.top) : item.bottom - item.top);
			}
			std::optional<size_t> index = drop_index(pt);
			if (index != m_drop_index) {
				m_drop_index = index;
				InvalidateRect(m_list, nullptr, FALSE);
			}
			return 0;
		}
		break;
	}

	case WM_LBUTTONUP:
		if (m_resizing) {
			m_resizing = false;
			ReleaseCapture();
			return 0;
		}
		if (m_dragging) {
			std::optional<size_t> index = m_drop_index;
			ReleaseCapture();
			if (index)
				move_to(*index);
			return 0;
		}
		break;

	case WM_CAPTURECHANGED:
		m_resizing = false;
		if (m_dragging) {
			m_dragging = false;
			m_drop_index.reset();
			InvalidateRect(m_list, nullptr, FALSE);
		}
		return 0;
	}

	LRESULT result = 0;
	if (m_theme.handle(hwnd, msg, wp, lp, result))
		return result;
	return DefWindowProcW(hwnd, msg, wp, lp);
}

}
