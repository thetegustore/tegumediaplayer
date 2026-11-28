// The export window: what it shows first, how a format changes the lists and the file's extension,
// exporting a file, cancelling, closing during an export, and the refusals. The window stays hidden
// and gets its messages sent directly.

#include "app/export/export_window.hpp"
#include "app/window_text.hpp"
#include "export/export_format.hpp"
#include "plugins/plugin_host.hpp"
#include "ui_strings.hpp"

#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <commctrl.h>

#include <algorithm>
#include <functional>
#include <numbers>
#include <cmath>
#include <cwchar>
#include <string>

using namespace tegu;

namespace {

// The FFmpeg plugin's, which export in processes that run this program
std::vector<export_format> formats;

// Half a second of a sine, which the export reads at once
class short_source final : public pcm_source {
public:
	format pcm_format() const override { return {44100, 2, usual_layout(2)}; }
	double duration() const override { return 0.5; }
	const export_metadata& metadata() const override { return m_metadata; }
	std::string error() const override { return {}; }
	bool read(float* out, size_t frames, size_t& read) override {
		read = std::min<size_t>(frames, 22050 - m_position);
		for (size_t i = 0; i < read * 2; i++)
			out[i] = 0.3f * float(std::sin(2 * std::numbers::pi * 440.0 * double((m_position * 2 + i) / 2) / 44100));
		m_position += read;
		return true;
	}

private:
	export_metadata m_metadata;
	size_t m_position = 0;
};

// Audio that never ends and takes its time, which only Cancel stops
class endless_source final : public pcm_source {
public:
	format pcm_format() const override { return {44100, 2, usual_layout(2)}; }
	double duration() const override { return NAN; }
	const export_metadata& metadata() const override { return m_metadata; }
	std::string error() const override { return {}; }
	bool read(float* out, size_t frames, size_t& read) override {
		Sleep(5);
		std::fill(out, out + frames * 2, 0.0f);
		read = frames;
		return true;
	}

private:
	export_metadata m_metadata;
};

// An export window over a hidden owner, recording its callbacks
struct fixture {
	HWND owner = nullptr;
	test::temporary_folder folder;
	export_window window;
	export_choices remembered;
	int remembers = 0;
	int closes = 0;

	explicit fixture(export_job::source_factory source = nullptr, export_choices choices = {}) {
		owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		if (!source)
			source = [](std::string&) -> std::unique_ptr<pcm_source> { return std::make_unique<short_source>(); };
		export_window::input input;
		input.source = std::move(source);
		input.formats = formats;
		input.source_path = (folder.path / L"song.mp3").wstring();
		input.source_format = {44100, 2, usual_layout(2)};
		input.choices = std::move(choices);
		export_window::callbacks cb;
		cb.remember = [this](const export_choices& c) {
			remembers++;
			remembered = c;
		};
		cb.closed = [this] { closes++; };
		window.create(GetModuleHandleW(nullptr), owner, std::move(input), std::move(cb));
	}

	~fixture() { DestroyWindow(owner); }

	std::vector<HWND> combos() const {
		std::vector<HWND> found;
		EnumChildWindows(window.hwnd(), [](HWND child, LPARAM lp) -> BOOL {
			wchar_t name[32] = {};
			GetClassNameW(child, name, 32);
			if (std::wstring_view(name) == L"ComboBox")
				reinterpret_cast<std::vector<HWND>*>(lp)->push_back(child);
			return TRUE;
		}, reinterpret_cast<LPARAM>(&found));

		// Top to bottom, which is the order the window made them in
		std::sort(found.begin(), found.end(), [&](HWND a, HWND b) { return top_of(a) < top_of(b); });
		return found;
	}
	int top_of(HWND control) const {
		RECT r;
		GetWindowRect(control, &r);
		return r.top;
	}
	HWND format_box() const { return combos()[0]; }
	HWND quality_box() const { return combos()[1]; }
	HWND rate_box() const { return combos()[2]; }
	HWND channels_box() const { return combos()[3]; }
	HWND file_box() const {
		// The window's own box, not the one inside the rate list
		HWND edit = nullptr;
		for (HWND child = GetWindow(window.hwnd(), GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
			wchar_t name[32] = {};
			GetClassNameW(child, name, 32);
			if (std::wstring_view(name) == L"Edit")
				edit = child;
		}
		return edit;
	}
	std::wstring status() const { return window_text(GetDlgItem(window.hwnd(), export_window::status_id)); }

	// Picks the item of the list the way the user does, with the notification
	void choose(HWND box, int index) {
		SendMessageW(box, CB_SETCURSEL, index, 0);
		SendMessageW(window.hwnd(), WM_COMMAND, MAKEWPARAM(0, CBN_SELCHANGE), reinterpret_cast<LPARAM>(box));
	}
	void choose_format(std::string_view id) {
		for (size_t i = 0; i < formats.size(); i++) {
			if (formats[i].format.id == id)
				choose(format_box(), int(i));
		}
	}
	void press(int id) { SendMessageW(window.hwnd(), WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(window.hwnd(), id))); }

	// Lets the window's posted messages through until the condition holds
	static bool pump_until(const std::function<bool()>& done, double seconds) {
		for (int i = 0; i < int(seconds * 200); i++) {
			MSG msg;
			while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}
			if (done())
				return true;
			Sleep(5);
		}
		return done();
	}
};

int count_of(HWND box) {
	return int(SendMessageW(box, CB_GETCOUNT, 0, 0));
}

void the_file_starts_beside_the_source_with_the_first_formats_extension() {
	fixture f;
	CHECK(window_text(f.file_box()) == (f.folder.path / L"song.wav").wstring());
	CHECK(count_of(f.format_box()) == int(formats.size()));
	CHECK(!f.window.exporting());
}

void the_last_export_comes_back() {
	export_choices last;
	last.format = "mp3";
	last.qualities = {{"mp3", 5}};
	last.sample_rate = 48000;
	last.layout = "mono";
	last.folder = L"C:\\music";
	fixture f(nullptr, last);
	CHECK(SendMessageW(f.format_box(), CB_GETCURSEL, 0, 0) == 5);
	CHECK(SendMessageW(f.quality_box(), CB_GETCURSEL, 0, 0) == 5);
	CHECK(window_text(f.file_box()) == L"C:\\music\\song.mp3");
	wchar_t rate[32] = {};
	SendMessageW(f.rate_box(), CB_GETLBTEXT, SendMessageW(f.rate_box(), CB_GETCURSEL, 0, 0), reinterpret_cast<LPARAM>(rate));
	CHECK(std::wstring(rate) == format_ui_string(str::export_window::hertz, 48000));
	CHECK(SendMessageW(f.channels_box(), CB_GETCURSEL, 0, 0) == 1);
}

// The lists hold what the format takes, and the extension of the file follows
void another_format_changes_the_lists_and_the_extension() {
	fixture f;
	f.choose_format("mp3");
	CHECK(count_of(f.quality_box()) == int(test::format_of(formats, "mp3").format.qualities.size()));
	CHECK(SendMessageW(f.quality_box(), CB_GETCURSEL, 0, 0) == int(test::format_of(formats, "mp3").format.default_quality));
	CHECK(window_text(f.file_box()) == (f.folder.path / L"song.mp3").wstring());

	// Opus takes only some rates
	f.choose_format("opus");
	CHECK(count_of(f.rate_box()) == int(export_sample_rates(test::format_of(formats, "opus").format).size()) + 1);
	CHECK(window_text(f.file_box()) == (f.folder.path / L"song.opus").wstring());

	// A name the user typed with an extension of its own stays
	SetWindowTextW(f.file_box(), (f.folder.path / L"mine.txt").c_str());
	f.choose_format("flac");
	CHECK(window_text(f.file_box()) == (f.folder.path / L"mine.txt").wstring());
}

void a_quality_stays_with_its_format() {
	fixture f;
	f.choose_format("mp3");
	f.choose(f.quality_box(), 4);
	f.choose_format("flac");
	f.choose_format("mp3");
	CHECK(SendMessageW(f.quality_box(), CB_GETCURSEL, 0, 0) == 4);
}

void exporting_writes_the_file_and_remembers_the_choices() {
	fixture f;
	f.choose_format("flac");
	f.choose(f.quality_box(), 1);
	f.choose(f.channels_box(), 1);
	std::filesystem::path path = f.folder.path / L"out.flac";
	SetWindowTextW(f.file_box(), path.c_str());
	f.press(IDOK);
	CHECK(fixture::pump_until([&] { return !f.window.exporting(); }, 10));
	CHECK(std::filesystem::exists(path));
	CHECK(f.status() == ui_string(str::export_window::done));
	CHECK(f.remembers == 1 && f.remembered.format == "flac" && f.remembered.qualities.at("flac") == 1 && f.remembered.layout == "mono");
	CHECK(f.remembered.folder == f.folder.path.wstring());
}

std::wstring item_text(HWND box, int index) {
	wchar_t text[64] = {};
	SendMessageW(box, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(text));
	return text;
}

// The source's choices say what the source has
void the_first_choices_name_the_source() {
	fixture f;
	CHECK(item_text(f.rate_box(), 0) == L"Source (44100 Hz)");
	CHECK(item_text(f.channels_box(), 0) == L"Source (Stereo)");
}

// Every layout the format holds is listed after the source's, and a format of two channels lists
// only mono and stereo
void the_channels_list_each_layout_the_format_holds() {
	fixture f;
	f.choose_format("wav");
	CHECK(item_text(f.channels_box(), 1) == L"Mono" && item_text(f.channels_box(), 2) == L"Stereo");
	bool has_7_1 = false;
	for (int i = 0; i < count_of(f.channels_box()); i++) {
		has_7_1 = has_7_1 || item_text(f.channels_box(), i) == L"7.1";
		CHECK(item_text(f.channels_box(), i) != L"binaural" && item_text(f.channels_box(), i) != L"7.1.4");
	}
	CHECK(has_7_1);
	f.choose_format("mp3");
	CHECK(count_of(f.channels_box()) == 3);
}

// A layout chosen in the list is the file's
void a_chosen_layout_is_the_files() {
	fixture f;
	f.choose_format("wav");
	for (int i = 0; i < count_of(f.channels_box()); i++) {
		if (item_text(f.channels_box(), i) == L"5.1")
			f.choose(f.channels_box(), i);
	}
	std::filesystem::path path = f.folder.path / L"surround.wav";
	SetWindowTextW(f.file_box(), path.c_str());
	f.press(IDOK);
	CHECK(fixture::pump_until([&] { return !f.window.exporting(); }, 10));
	CHECK(f.remembered.layout == "5.1");
	std::string error;
	std::optional<test::decoded_audio> back = test::decode_with_ffmpeg_plugin(path, error);
	CHECK(back && back->format.speakers == layout_of_name("5.1"));
}

// A rate that isn't in the list, typed with the unit or without it, exports at that rate and comes
// back in the box
void a_typed_sample_rate_exports_at_that_rate() {
	for (const wchar_t* typed : {L"32768", L"32768 Hz"}) {
		fixture f;
		f.choose_format("wav");
		SetWindowTextW(f.rate_box(), typed);
		std::filesystem::path path = f.folder.path / L"typed.wav";
		SetWindowTextW(f.file_box(), path.c_str());
		f.press(IDOK);
		CHECK(fixture::pump_until([&] { return !f.window.exporting(); }, 10));
		CHECK(f.status() == ui_string(str::export_window::done));
		CHECK(f.remembered.sample_rate == 32768);
		std::string error;
		std::optional<test::decoded_audio> back = test::decode_with_ffmpeg_plugin(path, error);
		CHECK(back && back->format.sample_rate == 32768);

		fixture again(nullptr, f.remembered);
		CHECK(window_text(again.rate_box()) == format_ui_string(str::export_window::hertz, 32768));
	}
}

void text_that_isnt_a_rate_is_refused() {
	for (const wchar_t* typed : {L"fast", L"44100.5", L"0", L""}) {
		fixture f;
		f.choose_format("wav");
		SetWindowTextW(f.rate_box(), typed);
		SetWindowTextW(f.file_box(), (f.folder.path / L"refused.wav").c_str());
		f.press(IDOK);
		CHECK(!f.window.exporting());
		CHECK(f.status() == ui_string(str::export_window::bad_rate));
		CHECK(f.remembers == 0 && !std::filesystem::exists(f.folder.path / L"refused.wav"));
	}
}

void a_file_without_an_extension_gets_the_formats() {
	fixture f;
	f.choose_format("wav");
	SetWindowTextW(f.file_box(), (f.folder.path / L"plain").c_str());
	f.press(IDOK);
	CHECK(fixture::pump_until([&] { return !f.window.exporting(); }, 10));
	CHECK(std::filesystem::exists(f.folder.path / L"plain.wav"));
}

void the_source_file_cant_be_the_target() {
	fixture f;
	f.choose_format("mp3");
	f.press(IDOK);
	CHECK(!f.window.exporting());
	CHECK(f.status() == ui_string(str::export_window::same_file));
	CHECK(f.remembers == 0);
}

void an_empty_file_name_is_refused() {
	fixture f;
	SetWindowTextW(f.file_box(), L"");
	f.press(IDOK);
	CHECK(!f.window.exporting() && f.status() == ui_string(str::export_window::no_file));
}

void cancel_stops_the_export_and_leaves_no_file() {
	fixture f([](std::string&) -> std::unique_ptr<pcm_source> { return std::make_unique<endless_source>(); });
	std::filesystem::path path = f.folder.path / L"endless.wav";
	SetWindowTextW(f.file_box(), path.c_str());
	f.press(IDOK);
	CHECK(f.window.exporting());
	CHECK(window_text(GetDlgItem(f.window.hwnd(), IDCANCEL)) == ui_string(str::export_window::cancel));
	Sleep(50);
	f.press(IDCANCEL);
	CHECK(fixture::pump_until([&] { return !f.window.exporting(); }, 10));
	CHECK(f.status() == ui_string(str::export_window::canceled));
	CHECK(!std::filesystem::exists(path));
	CHECK(window_text(GetDlgItem(f.window.hwnd(), IDCANCEL)) == ui_string(str::export_window::close));
	CHECK(f.closes == 0);
}

void closing_the_window_during_an_export_stops_it() {
	fixture f([](std::string&) -> std::unique_ptr<pcm_source> { return std::make_unique<endless_source>(); });
	SetWindowTextW(f.file_box(), (f.folder.path / L"endless.wav").c_str());
	f.press(IDOK);
	CHECK(f.window.exporting());
	SendMessageW(f.window.hwnd(), WM_CLOSE, 0, 0);
	CHECK(f.closes == 1);
	CHECK(!std::filesystem::exists(f.folder.path / L"endless.wav"));
}

void close_closes_the_window_when_nothing_runs() {
	fixture f;
	f.press(IDCANCEL);
	CHECK(f.closes == 1);
}

void a_source_that_cant_be_opened_shows_why() {
	fixture f([](std::string& error) -> std::unique_ptr<pcm_source> {
		error = "the audio is gone";
		return nullptr;
	});
	SetWindowTextW(f.file_box(), (f.folder.path / L"gone.wav").c_str());
	f.press(IDOK);
	CHECK(fixture::pump_until([&] { return !f.window.exporting(); }, 10));
	CHECK(f.status() == format_ui_string(str::export_window::failed, std::wstring(L"the audio is gone")));
	CHECK(!std::filesystem::exists(f.folder.path / L"gone.wav"));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	formats = test::ffmpeg_export_formats();
	const test::test_case tests[] = {
		{"the_file_starts_beside_the_source_with_the_first_formats_extension", the_file_starts_beside_the_source_with_the_first_formats_extension},
		{"the_last_export_comes_back", the_last_export_comes_back},
		{"another_format_changes_the_lists_and_the_extension", another_format_changes_the_lists_and_the_extension},
		{"a_quality_stays_with_its_format", a_quality_stays_with_its_format},
		{"exporting_writes_the_file_and_remembers_the_choices", exporting_writes_the_file_and_remembers_the_choices},
		{"the_first_choices_name_the_source", the_first_choices_name_the_source},
		{"the_channels_list_each_layout_the_format_holds", the_channels_list_each_layout_the_format_holds},
		{"a_chosen_layout_is_the_files", a_chosen_layout_is_the_files},
		{"a_typed_sample_rate_exports_at_that_rate", a_typed_sample_rate_exports_at_that_rate},
		{"text_that_isnt_a_rate_is_refused", text_that_isnt_a_rate_is_refused},
		{"a_file_without_an_extension_gets_the_formats", a_file_without_an_extension_gets_the_formats},
		{"the_source_file_cant_be_the_target", the_source_file_cant_be_the_target},
		{"an_empty_file_name_is_refused", an_empty_file_name_is_refused},
		{"cancel_stops_the_export_and_leaves_no_file", cancel_stops_the_export_and_leaves_no_file},
		{"closing_the_window_during_an_export_stops_it", closing_the_window_during_an_export_stops_it},
		{"close_closes_the_window_when_nothing_runs", close_closes_the_window_when_nothing_runs},
		{"a_source_that_cant_be_opened_shows_why", a_source_that_cant_be_opened_shows_why},
	};
	return test::run_tests(tests);
}
