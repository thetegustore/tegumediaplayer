// The Organya plugin as the player finds and runs it: its info and settings, a song playing to its
// end, the soundbank the options choose, changes of the settings while a song plays, and repeat at
// the song's repeat start without a gap. The plugin process is this program, run with
// plugin_host_argument. Audio goes to memory and the window stays hidden.
//
//   organya_plugin_test <folder holding organya.dll>

#include "audio/capture_output.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/org_file.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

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

// A player with the plugin in a hidden window, and a song of 16 steps of 100 ms that repeats from
// step 4
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	capture_output* audio = nullptr; // the player's
	std::unique_ptr<player> p;
	std::wstring song;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		auto output = std::make_unique<capture_output>(audio_output::format{48000, 2, 3});
		audio = output.get();
		p = std::make_unique<player>(window, window, std::move(output));
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		p->set_plugins(find_plugins(plugin_folder), executable);

		test::org_file file;
		file.repeat_start = 4;
		file.channels[0].notes = {{0, 40, 255, 200, 6}};
		file.channels[8].notes = {{0, 30, 1, 200, 6}, {8, 30, 1, 200, 6}};
		file.title = "Test song";
		std::vector<uint8_t> bytes = file.bytes();
		song = (folder.path / L"song.org").wstring();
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

std::wstring field(const std::vector<info_field>& fields, std::wstring_view name) {
	auto it = std::find_if(fields.begin(), fields.end(), [&](const info_field& f) { return f.name == name; });
	return it == fields.end() ? std::wstring() : it->value;
}

void declares_organya_songs() {
	std::string error;
	std::optional<plugin_description> plugin = read_plugin(plugin_folder / L"organya.dll", error);
	CHECK(plugin.has_value());
	if (!plugin)
		return;
	CHECK(plugin->name == "Organya");
	CHECK(plugin->extensions == std::vector<std::string>{"org"});
	CHECK(plugin->patterns.size() == 1 && plugin->patterns[0].file_offset == 0 && plugin->patterns[0].bytes == "Org-0");

	// The settings with values, then where the group of compatibility flags starts
	std::vector<std::string> ids;
	for (const plugin_setting& s : plugin->settings.settings) {
		if (has_value(s))
			ids.push_back(s.id);
	}
	CHECK(ids == std::vector<std::string>({"soundbank", "high_precision", "interpolation", "volume_levels", "tuning", "note_changes",
		"volume_bug_1_0", "cs_pizzicato_bug", "cs_volume_bug", "cs_percussion", "no_volume_ramp", "no_loop_bug"}));
	const std::vector<plugin_setting>& settings = plugin->settings.settings;
	CHECK(settings.size() == 13);
	if (settings.size() != 13)
		return;
	CHECK(settings[0].kind == msg::file);
	CHECK(settings[2].kind == msg::choice && settings[2].choices.size() == 4); // the interpolations
	CHECK(settings[3].kind == msg::group && settings[3].label == "Compatibility");
	CHECK(settings[4].kind == msg::choice && settings[4].choices.size() == 2); // the volume levels
}

// A soundbank chosen while the song plays is heard within the audio the player holds
void a_settings_change_is_heard_while_the_song_plays() {
	fixture f;
	std::wstring bank = (f.folder.path / L"silent.wdb").wstring();
	test::write_text(bank, std::string(100 * 256 + 42 * 4, '\0'));
	f.p->set_repeat(true);
	f.p->open(f.song, 0, "organya");
	CHECK(f.wait_until([&] { return f.p->has_media(); }, 4));
	auto loudest = [&] {
		f.audio->start_recording();
		Sleep(400);
		std::vector<float> samples = f.audio->stop_recording();
		float most = 0;
		for (float s : samples)
			most = std::max(most, std::abs(s));
		return most;
	};
	CHECK(loudest() > 0.01f);

	f.p->set_plugin_settings({{"organya", {{"soundbank", to_utf8(bank)}}}});
	Sleep(1500);
	CHECK(loudest() < 0.0001f);
	CHECK(!f.p->ended());
}

// The song plays with the soundbank the options choose, which the media information names
void plays_with_the_chosen_soundbank() {
	fixture f;
	std::wstring bank = (f.folder.path / L"silent.wdb").wstring();
	std::string bytes(100 * 256 + 42 * 4, '\0');
	test::write_text(bank, bytes);
	f.p->set_plugin_settings({{"organya", {{"soundbank", to_utf8(bank)}}}});
	f.p->open(f.song, 0, "organya");
	CHECK(f.wait_until([&] { return f.p->ended(); }, 6));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, L"Soundbank") == bank);
}

void a_soundbank_that_cant_be_read_is_reported() {
	fixture f;
	f.p->set_plugin_settings({{"organya", {{"soundbank", to_utf8((f.folder.path / L"missing.wdb").wstring())}}}});
	f.p->open(f.song, 0, "organya");
	CHECK(f.wait_until([&] { return f.p->title().find(L"missing.wdb can't be read") != std::wstring::npos; }, 4));
}

void plays_a_song_to_its_end() {
	fixture f;
	f.p->open(f.song, 0, "organya");
	CHECK(f.p->handler() == "organya");
	CHECK(f.wait_until([&] { return f.p->ended(); }, 6));
	CHECK(f.p->duration() == 1.6);

	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, ui_string(str::media_info::plugin)) == L"Organya");
	CHECK(info && field(info->file, L"Format") == L"Organya, version 2");
	CHECK(info && field(info->tags, L"Title") == L"Test song");
	CHECK(f.p->statistics().audio_decoded > 0);
}

// After the end at 1.6 s the song goes on at its repeat start at 0.4 s by itself
void repeats_from_the_repeat_start_without_a_gap() {
	fixture f;
	f.p->set_repeat(true);
	f.p->open(f.song, 0, "organya");
	CHECK(f.wait_until([&] { return f.p->has_media(); }, 4));
	Sleep(2300);
	CHECK(!f.p->ended());
	double position = f.p->position();
	CHECK(position > 0.4 && position < 1.6);
	CHECK(f.p->statistics().audio_gaps == 0);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: organya_plugin_test <folder holding organya.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"declares_organya_songs", declares_organya_songs},
		{"plays_a_song_to_its_end", plays_a_song_to_its_end},
		{"plays_with_the_chosen_soundbank", plays_with_the_chosen_soundbank},
		{"a_soundbank_that_cant_be_read_is_reported", a_soundbank_that_cant_be_read_is_reported},
		{"a_settings_change_is_heard_while_the_song_plays", a_settings_change_is_heard_while_the_song_plays},
		{"repeats_from_the_repeat_start_without_a_gap", repeats_from_the_repeat_start_without_a_gap},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
