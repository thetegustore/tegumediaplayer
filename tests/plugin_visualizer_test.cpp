// A visualizer plugin drawing in its own process while files without video play: what it draws and
// hears, its settings, the size it draws at, pausing, and how the player reports a visualizer that
// refuses, crashes, hangs or stops. The plugin processes are this program, run with
// plugin_host_argument. Audio goes to memory and the window stays hidden.
//
//   plugin_visualizer_test <folder holding tegu_test_plugin.dll> <folder holding tegu_test_visualizer.dll>

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "ui_strings.hpp"
#include "util/png_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <functional>
#include <memory>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;
std::filesystem::path visualizer_folder;

// Short, so the tests for a hung visualizer end soon
constexpr plugin_timeouts timeouts = {2000, 1500, 1000};

constexpr char visualizer_id[] = "tegu_test_visualizer";

// A player with the test plugin and the test visualizer in a hidden window
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	std::unique_ptr<player> p;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		p = std::make_unique<player>(window, window, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		std::vector<plugin_description> plugins = find_plugins(plugin_folder);
		std::vector<plugin_description> visualizers = find_plugins(visualizer_folder);
		plugins.insert(plugins.end(), visualizers.begin(), visualizers.end());
		p->set_plugins(std::move(plugins), executable, timeouts);
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	// Opens a file the test plugin plays in the mode: "songs" without video, "tone" with
	void open(const char* mode) {
		std::filesystem::path path = folder.path / (std::string(mode) + ".tegutest");
		test::write_text(path, std::string("TEGUTEST ") + mode);
		p->open(path.wstring(), 0, "tegu_test_plugin");
	}

	void set_visualizer_settings(const char* green, const char* mode) { p->set_plugin_settings({{visualizer_id, {{"green", green}, {"mode", mode}}}}); }

	// What the window shows
	pixel_image view() {
		std::wstring path = (folder.path / L"view.png").wstring();
		return p->save_view(path) ? read_png(path.c_str()) : pixel_image();
	}

	static bool wait_until(const std::function<bool()>& done, double seconds) {
		for (int i = 0; i < int(seconds * 100); i++) {
			if (done())
				return true;
			Sleep(10);
		}
		return done();
	}
};

uint32_t pixel_at(const pixel_image& image, int x, int y) {
	return image.empty() ? 0 : image.pixels[size_t(y) * size_t(image.width) + size_t(x)];
}

int red(uint32_t pixel) {
	return int((pixel >> 16) & 0xff);
}

int green(uint32_t pixel) {
	return int((pixel >> 8) & 0xff);
}

int blue(uint32_t pixel) {
	return int(pixel & 0xff);
}

// Whether the visualizer's picture fills the window: the middle and a corner have its green
bool shows_visualizer(fixture& f, int expected_green) {
	pixel_image image = f.view();
	if (image.empty())
		return false;
	uint32_t middle = pixel_at(image, image.width / 2, image.height / 2);
	uint32_t corner = pixel_at(image, 1, 1);
	return std::abs(green(middle) - expected_green) <= 2 && std::abs(green(corner) - expected_green) <= 2;
}

void finds_a_visualizer() {
	std::vector<plugin_description> plugins = find_plugins(visualizer_folder);
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;
	const plugin_description& v = plugins[0];
	CHECK(v.name == "Tegu test visualizer" && v.version == "1.0");
	CHECK(v.roles == std::vector<int64_t>{msg::visualizer});
	CHECK(v.extensions.empty() && v.patterns.empty());
	CHECK(v.settings.settings.size() == 2);
}

void draws_in_place_of_the_cover_art_while_audio_plays() {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));

	// It hears the tone
	CHECK(f.wait_until([&] {
		pixel_image image = f.view();
		return red(pixel_at(image, image.width / 2, image.height / 2)) > 250;
	}, 3));
	CHECK(f.p->visualizer_error().empty());
}

void without_a_visualizer_the_cover_art_shows() {
	fixture f;
	f.open("songs");
	CHECK(f.wait_until([&] {
		pixel_image image = f.view();
		uint32_t middle = pixel_at(image, image.width / 2, image.height / 2);
		return red(middle) > 200 && green(middle) < 50;
	}, 5));
}

void turning_the_visualizer_off_brings_the_cover_art_back() {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));
	f.p->set_visualizer("");
	CHECK(f.wait_until([&] {
		pixel_image image = f.view();
		uint32_t middle = pixel_at(image, image.width / 2, image.height / 2);
		return red(middle) > 200 && green(middle) < 50;
	}, 5));
}

void a_settings_change_reaches_the_visualizer() {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));
	f.set_visualizer_settings("40", "0");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 40); }, 3));
}

void draws_at_the_size_of_the_window() {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));

	// A square window would show a wide picture with bars above and below
	SetWindowPos(f.window, nullptr, 0, 0, 200, 200, SWP_NOZORDER | SWP_NOACTIVATE);
	f.p->video_window_changed();
	CHECK(f.wait_until([&] {
		pixel_image image = f.view();
		return image.width == 200 && image.height == 200 && shows_visualizer(f, 200);
	}, 3));
}

void its_clock_stops_while_paused() {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));

	// The visualizer draws while the file opens too, and the player can pause only an opened file
	CHECK(f.wait_until([&] { return f.p->has_media(); }, 5));
	f.p->set_paused(true);
	Sleep(200);
	auto clock_now = [&] {
		pixel_image image = f.view();
		return blue(pixel_at(image, image.width / 2, image.height / 2));
	};
	int paused_at = clock_now();
	Sleep(300);
	CHECK(clock_now() == paused_at);
	f.p->set_paused(false);
	CHECK(f.wait_until([&] { return clock_now() != paused_at; }, 2));
}

void video_shows_in_place_of_the_visualizer() {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));
	f.open("tone");
	CHECK(f.wait_until([&] { return f.p->has_media() && f.p->frame_time() >= 0; }, 4));
	CHECK(f.wait_until([&] { return !shows_visualizer(f, 200); }, 2));
}

// A visualizer that fails leaves the cover art and says why, and tries again with the next file
void reports_a_visualizer_that_fails(const char* mode, const std::wstring& reason) {
	fixture f;
	f.p->set_visualizer(visualizer_id);
	f.set_visualizer_settings("200", mode);
	f.open("songs");
	CHECK(f.wait_until([&] { return f.p->visualizer_error().find(reason) != std::wstring::npos; }, 6));
	CHECK(f.wait_until([&] {
		pixel_image image = f.view();
		return red(pixel_at(image, image.width / 2, image.height / 2)) > 200 && !shows_visualizer(f, 200);
	}, 3));

	f.set_visualizer_settings("200", "0");
	f.open("songs");
	CHECK(f.wait_until([&] { return shows_visualizer(f, 200); }, 5));
	CHECK(f.p->visualizer_error().empty());
}

void reports_a_visualizer_that_refuses() {
	reports_a_visualizer_that_fails("1", L"the test visualizer refuses");
}

void reports_a_visualizer_that_crashes() {
	reports_a_visualizer_that_fails("2", format_ui_string(str::plugin_process::stopped, std::wstring(L"Tegu test visualizer")));
}

void reports_a_visualizer_that_hangs() {
	reports_a_visualizer_that_fails("3", format_ui_string(str::plugin_process::stopped_responding, std::wstring(L"Tegu test visualizer")));
}

void reports_a_visualizer_that_stops_drawing() {
	reports_a_visualizer_that_fails("4", format_ui_string(str::plugin_visualizer::stopped_drawing, std::wstring(L"Tegu test visualizer")));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 3) {
		std::fprintf(stderr, "usage: plugin_visualizer_test <folder holding tegu_test_plugin.dll> <folder holding tegu_test_visualizer.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	visualizer_folder = argv[2];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"finds_a_visualizer", finds_a_visualizer},
		{"draws_in_place_of_the_cover_art_while_audio_plays", draws_in_place_of_the_cover_art_while_audio_plays},
		{"without_a_visualizer_the_cover_art_shows", without_a_visualizer_the_cover_art_shows},
		{"turning_the_visualizer_off_brings_the_cover_art_back", turning_the_visualizer_off_brings_the_cover_art_back},
		{"a_settings_change_reaches_the_visualizer", a_settings_change_reaches_the_visualizer},
		{"draws_at_the_size_of_the_window", draws_at_the_size_of_the_window},
		{"its_clock_stops_while_paused", its_clock_stops_while_paused},
		{"video_shows_in_place_of_the_visualizer", video_shows_in_place_of_the_visualizer},
		{"reports_a_visualizer_that_refuses", reports_a_visualizer_that_refuses},
		{"reports_a_visualizer_that_crashes", reports_a_visualizer_that_crashes},
		{"reports_a_visualizer_that_hangs", reports_a_visualizer_that_hangs},
		{"reports_a_visualizer_that_stops_drawing", reports_a_visualizer_that_stops_drawing},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
