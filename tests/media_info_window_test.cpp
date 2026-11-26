// The media information window: its tabs, the General form, the location, how it closes, and the
// input it leaves alone. The window stays hidden and gets its messages sent directly.

#include "app/media_info/media_info_window.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <commctrl.h>

#include <string>

using namespace tegu;

namespace {

std::shared_ptr<const media_info> tagged_file() {
	auto info = std::make_shared<media_info>();
	info->path = L"C:\\music\\a.m4a";
	info->cover = {std::vector<uint32_t>(4 * 2, 0xff336699), 4, 2};
	info->file = {{L"Format", L"MP4"}};
	info->tags = {{L"Title", L"A Title"}, {L"Track", L"3/12"}, {L"Year", L"2024"}, {L"Encoder", L"Lavf"}, {L"Comment", L"one\ntwo"}};
	info->streams = {{0, L"Audio", {{L"Codec", L"AAC"}}}};
	return info;
}

// A media information window over a hidden owner, describing what the test sets, and counting its
// closes
struct fixture {
	HWND owner = nullptr;
	media_info_window window;
	media_snapshot now;
	int closes = 0;

	fixture() {
		owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		window.create(GetModuleHandleW(nullptr), owner, [this] { return now; }, [this] { closes++; });
	}

	~fixture() { DestroyWindow(owner); }

	LRESULT send(UINT msg, WPARAM wp = 0, LPARAM lp = 0) { return SendMessageW(window.hwnd(), msg, wp, lp); }

	HWND control(int id) const { return GetDlgItem(window.hwnd(), id); }

	std::wstring text(int id) const {
		HWND c = control(id);
		std::wstring s(size_t(GetWindowTextLengthW(c)), L'\0');
		GetWindowTextW(c, s.data(), int(s.size() + 1));
		return s;
	}

	void choose_tab(int index) {
		HWND tabs = control(media_info_window::tab_id);
		TabCtrl_SetCurSel(tabs, index);
		NMHDR header = {tabs, UINT_PTR(media_info_window::tab_id), UINT(TCN_SELCHANGE)};
		send(WM_NOTIFY, media_info_window::tab_id, reinterpret_cast<LPARAM>(&header));
	}
};

void opens_on_general_with_nothing_shown() {
	fixture f;
	CHECK(f.window.current_tab() == info_tab_id::general);
	CHECK(!IsWindowVisible(f.window.hwnd()));
	CHECK(TabCtrl_GetItemCount(f.control(media_info_window::tab_id)) == 4);
	CHECK(f.text(title_field_id).empty());
	CHECK(f.text(media_info_window::location_id).empty());
}

void general_shows_the_common_tags() {
	fixture f;
	f.now.info = tagged_file();
	f.window.refresh();
	CHECK(f.text(title_field_id) == L"A Title");
	CHECK(f.text(track_field_id) == L"3");
	CHECK(f.text(track_total_field_id) == L"12");
	CHECK(f.text(date_field_id) == L"2024");
	CHECK(f.text(encoded_by_field_id) == L"Lavf");
	CHECK(f.text(comments_field_id) == L"one\r\ntwo");
	CHECK(f.text(artist_field_id).empty());
	CHECK(SendMessageW(f.control(cover_art_id), STM_GETIMAGE, IMAGE_BITMAP, 0) != 0);
	CHECK(f.text(media_info_window::location_id) == L"C:\\music\\a.m4a");
}

// Tags count by their names whatever their case, spaces and underscores, and under the other names
// formats and plugins give them
void general_finds_tags_under_their_other_names() {
	fixture f;
	auto info = std::make_shared<media_info>(*tagged_file());
	info->tags = {{L"COMMENTS", L"notes"}, {L"TRACKNUMBER", L"5"}, {L"total_tracks", L"9"}, {L"Performer", L"Someone"}};
	f.now.info = info;
	f.window.refresh();
	CHECK(f.text(comments_field_id) == L"notes");
	CHECK(f.text(track_field_id) == L"5");
	CHECK(f.text(track_total_field_id) == L"9");
	CHECK(f.text(artist_field_id) == L"Someone");
}

void closing_the_file_clears_the_form() {
	fixture f;
	f.now.info = tagged_file();
	f.window.refresh();
	f.now.info = nullptr;
	f.window.refresh();
	CHECK(f.text(title_field_id).empty());
	CHECK(f.text(media_info_window::location_id).empty());
}

void choosing_a_tab_shows_only_its_controls() {
	fixture f;
	f.now.info = tagged_file();
	f.window.refresh();
	HWND title = f.control(title_field_id);
	HWND codec = f.control(codec_list_id);

	// Hidden windows report their children hidden, so the style says what the tab showed
	auto shown = [](HWND c) { return (GetWindowLongW(c, GWL_STYLE) & WS_VISIBLE) != 0; };
	CHECK(shown(title) && !shown(codec));
	f.choose_tab(2);
	CHECK(f.window.current_tab() == info_tab_id::codec);
	CHECK(!shown(title) && shown(codec));
	CHECK(ListView_GetItemCount(codec) == 1);
	CHECK(f.text(media_info_window::location_id) == L"C:\\music\\a.m4a");
}

void close_escape_and_close_box_each_close_it() {
	for (UINT msg : {UINT(IDOK), UINT(IDCANCEL), UINT(0)}) {
		fixture f;
		if (msg)
			f.send(WM_COMMAND, msg);
		else
			f.send(WM_CLOSE);
		CHECK(f.closes == 1);
		CHECK(!f.window.hwnd());
	}
}

void enter_is_close() {
	fixture f;
	CHECK(f.send(DM_GETDEFID) == MAKELRESULT(IDOK, DC_HASDEFID));
}

void other_input_is_left_alone() {
	fixture f;
	f.now.info = tagged_file();
	f.window.refresh();
	f.send(WM_KEYDOWN, VK_SPACE);
	f.send(WM_COMMAND, 999);
	NMHDR header = {f.control(title_field_id), UINT_PTR(title_field_id), UINT(NM_CLICK)};
	f.send(WM_NOTIFY, title_field_id, reinterpret_cast<LPARAM>(&header));
	CHECK(f.closes == 0);
	CHECK(f.window.current_tab() == info_tab_id::general);
	CHECK(f.text(title_field_id) == L"A Title");
}

void destroying_the_object_is_not_a_close() {
	int closes = 0;
	HWND owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		media_info_window window;
		window.create(GetModuleHandleW(nullptr), owner, [] { return media_snapshot{}; }, [&] { closes++; });
	}
	CHECK(closes == 0);
	DestroyWindow(owner);
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"opens_on_general_with_nothing_shown", opens_on_general_with_nothing_shown},
		{"general_shows_the_common_tags", general_shows_the_common_tags},
		{"general_finds_tags_under_their_other_names", general_finds_tags_under_their_other_names},
		{"closing_the_file_clears_the_form", closing_the_file_clears_the_form},
		{"choosing_a_tab_shows_only_its_controls", choosing_a_tab_shows_only_its_controls},
		{"close_escape_and_close_box_each_close_it", close_escape_and_close_box_each_close_it},
		{"enter_is_close", enter_is_close},
		{"other_input_is_left_alone", other_input_is_left_alone},
		{"destroying_the_object_is_not_a_close", destroying_the_object_is_not_a_close},
	};
	return test::run_tests(tests);
}
