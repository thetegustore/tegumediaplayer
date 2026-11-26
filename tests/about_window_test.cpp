// The about window: the version it shows, the license of each library, how it closes, and the input
// it leaves alone. The window stays hidden and gets its messages sent directly.

#include "app/about/about_window.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"
#include "version.hpp"

#include <string>

using namespace tegu;

namespace {

// An about window over a hidden owner, counting its closes
struct fixture {
	HWND owner = nullptr;
	about_window window;
	int closes = 0;

	fixture() {
		owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		window.create(GetModuleHandleW(nullptr), owner, [this] { closes++; });
	}

	~fixture() { DestroyWindow(owner); }

	LRESULT send(UINT msg, WPARAM wp = 0, LPARAM lp = 0) { return SendMessageW(window.hwnd(), msg, wp, lp); }

	std::wstring text(int id) const {
		HWND control = GetDlgItem(window.hwnd(), id);
		std::wstring s(size_t(GetWindowTextLengthW(control)), L'\0');
		GetWindowTextW(control, s.data(), int(s.size() + 1));
		return s;
	}

	void choose(int index) {
		HWND list = GetDlgItem(window.hwnd(), about_window::library_list_id);
		SendMessageW(list, LB_SETCURSEL, index, 0);
		send(WM_COMMAND, MAKEWPARAM(about_window::library_list_id, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list));
	}
};

void shows_the_version() {
	fixture f;
	CHECK(f.text(about_window::version_id) == format_ui_string(str::about_window::version, std::wstring_view(L"" TEGU_VERSION_STRING)));
	CHECK(!IsWindowVisible(f.window.hwnd()));
}

void lists_each_library() {
	fixture f;
	HWND list = GetDlgItem(f.window.hwnd(), about_window::library_list_id);
	CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == LRESULT(third_party_libraries().size()));
}

void opens_on_the_first_license() {
	fixture f;
	std::wstring license = f.text(about_window::license_text_id);
	CHECK(license.starts_with(L"FFmpeg "));
	CHECK(license.find(L"GNU LESSER GENERAL PUBLIC LICENSE") != std::wstring::npos);
}

void choosing_a_library_shows_its_license_with_windows_line_ends() {
	fixture f;
	f.choose(1);
	std::wstring license = f.text(about_window::license_text_id);
	CHECK(license.starts_with(L"JSON for Modern C++ "));
	CHECK(license.find(L"MIT License") != std::wstring::npos);
	for (size_t i = license.find(L'\n'); i != std::wstring::npos; i = license.find(L'\n', i + 1))
		CHECK(i > 0 && license[i - 1] == L'\r');
	CHECK(f.closes == 0);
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
	f.send(WM_KEYDOWN, VK_SPACE);
	f.send(WM_COMMAND, 999);
	HWND list = GetDlgItem(f.window.hwnd(), about_window::library_list_id);
	f.send(WM_COMMAND, MAKEWPARAM(about_window::library_list_id, LBN_DBLCLK), reinterpret_cast<LPARAM>(list));
	CHECK(f.closes == 0);
	CHECK(f.text(about_window::license_text_id).starts_with(L"FFmpeg "));
}

void destroying_the_object_is_not_a_close() {
	int closes = 0;
	HWND owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		about_window window;
		window.create(GetModuleHandleW(nullptr), owner, [&] { closes++; });
	}
	CHECK(closes == 0);
	DestroyWindow(owner);
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"shows_the_version", shows_the_version},
		{"lists_each_library", lists_each_library},
		{"opens_on_the_first_license", opens_on_the_first_license},
		{"choosing_a_library_shows_its_license_with_windows_line_ends", choosing_a_library_shows_its_license_with_windows_line_ends},
		{"close_escape_and_close_box_each_close_it", close_escape_and_close_box_each_close_it},
		{"enter_is_close", enter_is_close},
		{"other_input_is_left_alone", other_input_is_left_alone},
		{"destroying_the_object_is_not_a_close", destroying_the_object_is_not_a_close},
	};
	return test::run_tests(tests);
}
