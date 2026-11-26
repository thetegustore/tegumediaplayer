// The playlist panel: what it shows, the keys and buttons it acts on, the input it leaves alone, and
// dragging its edge. The panel lives in a hidden window and gets its messages sent directly.

#include "app/playlist/playlist_panel.hpp"
#include "ui_strings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <commctrl.h>

#include <string>
#include <vector>

using namespace tegu;

namespace {

// A panel in a hidden window over a playlist of three items, which records its callbacks and
// changes the playlist as the main window does
struct fixture {
	HWND parent = nullptr;
	playlist items;
	playlist_panel panel;
	std::vector<size_t> played;
	int adds = 0;
	int saves = 0;
	int clears = 0;
	int leaves = 0;
	int width_changes = 0;

	fixture() {
		items.assign({{L"C:\\music\\a.mp3", L"Song A", 65.0}, {L"C:\\music\\b.mp3"}, {L"C:\\music\\c.mp3", L"", 3725.0}}, 1);
		parent = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		playlist_panel::callbacks cb;
		cb.play = [this](size_t index) { played.push_back(index); };
		cb.add = [this](std::vector<std::filesystem::path>) { adds++; };
		cb.remove = [this](std::vector<size_t> indices) {
			items.remove(indices);
			panel.refresh();
		};
		cb.move = [this](std::vector<size_t> indices, size_t to) {
			size_t first = items.move(indices, to);
			panel.refresh();
			return first;
		};
		cb.save = [this] { saves++; };
		cb.clear = [this] { clears++; };
		cb.width_changed = [this] { width_changes++; };
		cb.leave = [this] { leaves++; };
		panel.create(GetModuleHandleW(nullptr), parent, items, std::move(cb));
		SetWindowPos(panel.hwnd(), nullptr, 400, 0, 300, 500, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}

	~fixture() { DestroyWindow(parent); }

	HWND list() const { return panel.list(); }
	HWND button(int id) const { return GetDlgItem(panel.hwnd(), id); }

	std::wstring cell(int row, int column) const {
		wchar_t text[128] = {};
		ListView_GetItemText(list(), row, column, text, int(std::size(text)));
		return text;
	}

	void key(WPARAM key, UINT msg = WM_KEYDOWN) { SendMessageW(list(), msg, key, 0); }
	void click(int id) { SendMessageW(panel.hwnd(), WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(button(id))); }

	std::wstring order() const {
		std::wstring out;
		for (size_t i = 0; i < items.size(); i++)
			out += items[i].location.substr(9, 1);
		return out;
	}

	bool nothing_called() const { return played.empty() && adds == 0 && saves == 0 && clears == 0 && leaves == 0 && width_changes == 0 && order() == L"abc"; }
};

void the_list_shows_names_and_lengths() {
	fixture f;
	CHECK(ListView_GetItemCount(f.list()) == 3);
	CHECK(f.cell(0, 0) == L"Song A" && f.cell(0, 1) == L"1:05");
	CHECK(f.cell(1, 0) == L"b.mp3" && f.cell(1, 1).empty());
	CHECK(f.cell(2, 1) == L"1:02:05");
}

void enter_plays_the_focused_item() {
	fixture f;
	f.panel.select(2, 1);
	f.key(VK_RETURN);
	CHECK(f.played == std::vector<size_t>{2});
}

void delete_removes_the_chosen_items() {
	fixture f;
	f.panel.select(0, 2);
	f.key(VK_DELETE);
	CHECK(f.order() == L"c");
	CHECK(ListView_GetItemCount(f.list()) == 1);
	CHECK(f.panel.selected() == std::vector<size_t>{0});
}

void alt_arrows_move_the_chosen_items() {
	fixture f;
	f.panel.select(2, 1);
	f.key(VK_UP, WM_SYSKEYDOWN);
	CHECK(f.order() == L"acb");
	CHECK(f.panel.selected() == std::vector<size_t>{1});
	f.key(VK_UP, WM_SYSKEYDOWN);
	f.key(VK_UP, WM_SYSKEYDOWN); // at the top already
	CHECK(f.order() == L"cab");
	f.key(VK_DOWN, WM_SYSKEYDOWN);
	CHECK(f.order() == L"acb");
}

void escape_hands_the_keyboard_back() {
	fixture f;
	f.key(VK_ESCAPE);
	CHECK(f.leaves == 1);
	CHECK(f.played.empty());
}

void other_keys_are_left_alone() {
	fixture f;
	f.panel.select(1, 1);
	f.key('X');
	f.key(VK_SPACE);
	f.key(VK_LEFT, WM_SYSKEYDOWN);
	CHECK(f.nothing_called());
}

void buttons_follow_the_choice() {
	fixture f;
	f.panel.select(0, 0);
	CHECK(!IsWindowEnabled(f.button(playlist_panel::remove_id)));
	CHECK(IsWindowEnabled(f.button(playlist_panel::add_id)));
	f.panel.select(0, 1);
	CHECK(IsWindowEnabled(f.button(playlist_panel::remove_id)));
	CHECK(!IsWindowEnabled(f.button(playlist_panel::move_up_id)));
	CHECK(IsWindowEnabled(f.button(playlist_panel::move_down_id)));
	f.click(playlist_panel::move_down_id);
	CHECK(f.order() == L"bac");
	f.click(playlist_panel::remove_id);
	CHECK(f.order() == L"bc");
}

void double_click_plays_the_item() {
	fixture f;
	NMITEMACTIVATE activate = {};
	activate.hdr = {f.list(), UINT_PTR(playlist_panel::list_id), UINT(NM_DBLCLK)};
	activate.iItem = 0;
	SendMessageW(f.panel.hwnd(), WM_NOTIFY, playlist_panel::list_id, reinterpret_cast<LPARAM>(&activate));
	CHECK(f.played == std::vector<size_t>{0});
	activate.iItem = -1; // below the items
	SendMessageW(f.panel.hwnd(), WM_NOTIFY, playlist_panel::list_id, reinterpret_cast<LPARAM>(&activate));
	CHECK(f.played.size() == 1);
}

std::wstring header_text(HWND list, int column) {
	wchar_t text[64] = {};
	HDITEMW item = {};
	item.mask = HDI_TEXT;
	item.pszText = text;
	item.cchTextMax = int(std::size(text));
	Header_GetItem(ListView_GetHeader(list), column, &item);
	return text;
}

// Columns come in the panel's order whatever order they're given in, and unknown ones are left out
void columns_show_in_their_order() {
	fixture f;
	CHECK(f.panel.columns() == std::vector<playlist_column>{{"length"}});
	f.panel.set_columns({{"length"}, {"bogus", 50}, {"path", 300}, {"file_name"}});
	CHECK((f.panel.columns() == std::vector<playlist_column>{{"file_name"}, {"path", 300}, {"length"}}));
	CHECK(Header_GetItemCount(ListView_GetHeader(f.list())) == 4);
	namespace s = str::playlist_panel;
	CHECK(header_text(f.list(), 0) == ui_string(s::title_column) && header_text(f.list(), 1) == ui_string(s::file_name_column) && header_text(f.list(), 2) == ui_string(s::path_column));
	CHECK(f.cell(0, 1) == L"a.mp3" && f.cell(0, 2) == L"C:\\music\\a.mp3" && f.cell(0, 3) == L"1:05");
}

// The title takes the width the other columns leave
void the_title_fills_the_list() {
	fixture f;
	f.panel.set_columns({{"path", 120}});
	RECT client;
	GetClientRect(f.list(), &client);
	int dpi = int(GetDpiForWindow(f.list()));
	CHECK(ListView_GetColumnWidth(f.list(), 1) == MulDiv(120, dpi, 96));
	CHECK(ListView_GetColumnWidth(f.list(), 0) + ListView_GetColumnWidth(f.list(), 1) == client.right);
}

// A column the user widens keeps its width, at 96 DPI
void a_widened_column_keeps_its_width() {
	fixture f;
	f.panel.set_columns({{"path", 120}});
	int dpi = int(GetDpiForWindow(f.list()));
	ListView_SetColumnWidth(f.list(), 1, MulDiv(150, dpi, 96));
	CHECK((f.panel.columns() == std::vector<playlist_column>{{"path", 150}}));
}

// The right edge stays, and the left edge follows the pointer
void dragging_the_edge_changes_the_width() {
	fixture f;
	int before = f.panel.width_96();
	int dpi = int(GetDpiForWindow(f.panel.hwnd()));
	SendMessageW(f.panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 100));
	SendMessageW(f.panel.hwnd(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-98, 100));
	SendMessageW(f.panel.hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(-98, 100));
	CHECK(f.width_changes == 1);
	CHECK(f.panel.width_96() == MulDiv(300 + 100, 96, dpi));
	CHECK(f.panel.width_96() != before);

	// Not below the narrowest
	SendMessageW(f.panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 100));
	SendMessageW(f.panel.hwnd(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(290, 100));
	SendMessageW(f.panel.hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(290, 100));
	CHECK(f.panel.width_96() == playlist_panel::min_width);
}

void a_click_inside_does_not_resize() {
	fixture f;
	SendMessageW(f.panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(150, 490));
	SendMessageW(f.panel.hwnd(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(50, 490));
	SendMessageW(f.panel.hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(50, 490));
	CHECK(f.nothing_called());
}

}

int main() {
	const test::test_case tests[] = {
		{"the_list_shows_names_and_lengths", the_list_shows_names_and_lengths},
		{"enter_plays_the_focused_item", enter_plays_the_focused_item},
		{"delete_removes_the_chosen_items", delete_removes_the_chosen_items},
		{"alt_arrows_move_the_chosen_items", alt_arrows_move_the_chosen_items},
		{"escape_hands_the_keyboard_back", escape_hands_the_keyboard_back},
		{"other_keys_are_left_alone", other_keys_are_left_alone},
		{"buttons_follow_the_choice", buttons_follow_the_choice},
		{"double_click_plays_the_item", double_click_plays_the_item},
		{"columns_show_in_their_order", columns_show_in_their_order},
		{"the_title_fills_the_list", the_title_fills_the_list},
		{"a_widened_column_keeps_its_width", a_widened_column_keeps_its_width},
		{"dragging_the_edge_changes_the_width", dragging_the_edge_changes_the_width},
		{"a_click_inside_does_not_resize", a_click_inside_does_not_resize},
	};
	return test::run_tests(tests);
}
