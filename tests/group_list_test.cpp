// The list of the media information window's list tabs: what it shows, how new groups keep the
// chosen rows, copying, and the keys it leaves alone. The list stays hidden.

#include "app/media_info/group_list.hpp"
#include "ui_strings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <commctrl.h>

#include <string>

using namespace tegu;

namespace {

const std::vector<info_group> two_groups = {
	{L"File", {{L"Format", L"Matroska"}, {L"Length", L"0:02"}}},
	{L"Tags", {{L"Title", L"A"}}},
};

// A list in a hidden window
struct fixture {
	HWND parent = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 400, 300, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	group_list list;

	fixture() { list.create(parent, 200); }
	~fixture() { DestroyWindow(parent); }

	int rows() const { return ListView_GetItemCount(list.hwnd()); }
	void choose(int item) { ListView_SetItemState(list.hwnd(), item, LVIS_SELECTED, LVIS_SELECTED); }
	bool chosen(int item) const { return ListView_GetItemState(list.hwnd(), item, LVIS_SELECTED) == LVIS_SELECTED; }

	std::wstring cell(int item, int column) const {
		wchar_t text[256] = {};
		ListView_GetItemText(list.hwnd(), item, column, text, int(std::size(text)));
		return text;
	}

	std::wstring heading(int index) const {
		wchar_t text[256] = {};
		LVGROUP group = {sizeof(group)};
		group.mask = LVGF_HEADER;
		group.pszHeader = text;
		group.cchHeader = int(std::size(text));
		ListView_GetGroupInfoByIndex(list.hwnd(), index, &group);
		return text;
	}

	bool key(WORD vk, LRESULT& result) {
		NMLVKEYDOWN down = {{list.hwnd(), 200, UINT(LVN_KEYDOWN)}, vk, 0};
		return list.notify(down.hdr, result);
	}
};

// Holds Ctrl down in this thread's keyboard state until destroyed
struct ctrl_held {
	BYTE keys[256] = {};
	BYTE saved = 0;
	ctrl_held() {
		GetKeyboardState(keys);
		saved = keys[VK_CONTROL];
		keys[VK_CONTROL] = 0x80;
		SetKeyboardState(keys);
	}
	~ctrl_held() {
		keys[VK_CONTROL] = saved;
		SetKeyboardState(keys);
	}
};

void starts_empty_and_says_no_file_is_open() {
	fixture f;
	CHECK(f.rows() == 0);
	NMLVEMPTYMARKUP markup = {{f.list.hwnd(), 200, UINT(LVN_GETEMPTYMARKUP)}};
	LRESULT result = 0;
	CHECK(f.list.notify(markup.hdr, result) && result == TRUE);
	CHECK(std::wstring(markup.szMarkup) == ui_string(str::group_list::no_file));
}

void shows_rows_under_their_headings() {
	fixture f;
	f.list.set_groups(two_groups);
	CHECK(f.rows() == 3);
	CHECK(f.cell(0, 0) == L"Format" && f.cell(0, 1) == L"Matroska");
	CHECK(f.cell(2, 0) == L"Title" && f.cell(2, 1) == L"A");
	CHECK(f.heading(0) == L"File" && f.heading(1) == L"Tags");
}

void new_values_keep_the_chosen_rows() {
	fixture f;
	f.list.set_groups(two_groups);
	f.choose(1);
	std::vector<info_group> later = two_groups;
	later[0].fields[1].value = L"0:03";
	later[1].title = L"Tags (more)";
	f.list.set_groups(later);
	CHECK(f.cell(1, 1) == L"0:03");
	CHECK(f.heading(1) == L"Tags (more)");
	CHECK(f.chosen(1));
}

void new_rows_start_over() {
	fixture f;
	f.list.set_groups(two_groups);
	f.choose(1);
	std::vector<info_group> later = two_groups;
	later[1].fields.push_back({L"Artist", L"B"});
	f.list.set_groups(later);
	CHECK(f.rows() == 4);
	CHECK(ListView_GetSelectedCount(f.list.hwnd()) == 0);

	f.list.set_groups({});
	CHECK(f.rows() == 0);
}

void chosen_rows_copy_under_their_headings() {
	fixture f;
	f.list.set_groups(two_groups);
	CHECK(f.list.selected_text().empty());
	f.choose(1);
	f.choose(2);
	const std::vector<info_field>& file = two_groups[0].fields;
	const std::vector<info_field>& tags = two_groups[1].fields;
	std::wstring length = format_ui_string(str::group_list::copied_field, file[1].name, file[1].value);
	std::wstring title = format_ui_string(str::group_list::copied_field, tags[0].name, tags[0].value);
	CHECK(f.list.selected_text() == L"File\r\n" + length + L"\r\n\r\nTags\r\n" + title + L"\r\n");
}

void ctrl_a_chooses_every_row() {
	fixture f;
	f.list.set_groups(two_groups);
	ctrl_held ctrl;
	LRESULT result = 1;
	CHECK(f.key('A', result) && result == 0);
	CHECK(int(ListView_GetSelectedCount(f.list.hwnd())) == f.rows());
}

void other_input_is_left_alone() {
	fixture f;
	f.list.set_groups(two_groups);
	LRESULT result = 0;
	CHECK(!f.key('A', result)); // without Ctrl
	CHECK(!f.key('C', result));
	{
		ctrl_held ctrl;
		CHECK(!f.key('X', result));
	}
	NMHDR other = {f.parent, 201, UINT(LVN_GETEMPTYMARKUP)};
	CHECK(!f.list.notify(other, result));
	CHECK(ListView_GetSelectedCount(f.list.hwnd()) == 0);
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"starts_empty_and_says_no_file_is_open", starts_empty_and_says_no_file_is_open},
		{"shows_rows_under_their_headings", shows_rows_under_their_headings},
		{"new_values_keep_the_chosen_rows", new_values_keep_the_chosen_rows},
		{"new_rows_start_over", new_rows_start_over},
		{"chosen_rows_copy_under_their_headings", chosen_rows_copy_under_their_headings},
		{"ctrl_a_chooses_every_row", ctrl_a_chooses_every_row},
		{"other_input_is_left_alone", other_input_is_left_alone},
	};
	return test::run_tests(tests);
}
