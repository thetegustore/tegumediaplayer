// The OpenMPT plugin as the player finds and runs it: its info and settings, a song playing to its
// end, and a file that isn't a module. The plugin process is this program, run with
// plugin_host_argument. Audio goes to memory and the window stays hidden.
//
//   openmpt_plugin_test <folder holding openmpt.dll>

#include "audio/capture_output.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/mod_file.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <memory>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;

// A player with the plugin in a hidden window, and a module to play
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	std::unique_ptr<player> p;
	std::wstring song;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		p = std::make_unique<player>(window, window, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		p->set_plugins(find_plugins(plugin_folder), executable);

		std::vector<uint8_t> bytes = test::mod_file().bytes();
		song = (folder.path / L"song.mod").wstring();
		test::write_text(song, std::string(bytes.begin(), bytes.end()));
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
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

std::wstring field(const std::vector<info_field>& fields, const wchar_t* name) {
	auto it = std::find_if(fields.begin(), fields.end(), [&](const info_field& f) { return f.name == name; });
	return it == fields.end() ? std::wstring() : it->value;
}

void declares_module_files() {
	std::string error;
	std::optional<plugin_description> plugin = read_plugin(plugin_folder / L"openmpt.dll", error);
	CHECK(plugin.has_value());
	if (!plugin)
		return;
	CHECK(plugin->name == "OpenMPT");
	for (const char* extension : {"mod", "xm", "it", "s3m"})
		CHECK(std::find(plugin->extensions.begin(), plugin->extensions.end(), extension) != plugin->extensions.end());

	// The MIDI plugin plays these
	CHECK(std::find(plugin->extensions.begin(), plugin->extensions.end(), "mid") == plugin->extensions.end());

	std::vector<std::string> ids;
	for (const plugin_setting& s : plugin->settings.settings) {
		if (has_value(s))
			ids.push_back(s.id);
	}
	CHECK(ids == std::vector<std::string>({"rate", "interpolation", "stereo_separation", "volume_ramping", "amiga_resampler"}));
}

void plays_a_song_to_its_end() {
	fixture f;
	f.p->open(f.song, 0, "openmpt");
	CHECK(f.p->handler() == "openmpt");
	CHECK(f.wait_until([&] { return f.p->ended(); }, 10));
	CHECK(f.p->duration() > 0.9 && f.p->duration() < 1);

	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, L"Format") == L"ProTracker MOD (M.K.)");
	CHECK(info && !info->streams.empty() && field(info->streams[0].fields, L"Module channels") == L"4");
	CHECK(f.p->statistics().audio_decoded > 0);
}

void a_file_that_isnt_a_module_is_reported() {
	fixture f;
	std::wstring other = (f.folder.path / L"other.mod").wstring();
	test::write_text(other, std::string(100, 'A'));
	f.p->open(other, 0, "openmpt");
	CHECK(f.wait_until([&] { return f.p->title().find(L"isn't a song libopenmpt can play") != std::wstring::npos; }, 4));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: openmpt_plugin_test <folder holding openmpt.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"declares_module_files", declares_module_files},
		{"plays_a_song_to_its_end", plays_a_song_to_its_end},
		{"a_file_that_isnt_a_module_is_reported", a_file_that_isnt_a_module_is_reported},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
