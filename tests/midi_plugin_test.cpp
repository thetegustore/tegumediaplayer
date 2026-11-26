// The MIDI plugin as the player finds and runs it: its info and settings, a song playing to its end,
// a sound set that can't be read, and repeat at the song's loop start without a gap. The plugin
// process is this program, run with plugin_host_argument. Audio goes to memory and the window stays
// hidden.
//
//   midi_plugin_test <folder holding midi.dll>

#include "audio/capture_output.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/midi_file.hpp"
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

// A player with the plugin in a hidden window, and a song of 2 s of piano notes that loops from 1 s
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

		test::midi_file file;
		file.tracks.resize(1);
		test::midi_file::track& t = file.tracks[0];
		t.add_meta(0, 0x03, "Test song");
		for (int beat = 0; beat < 4; beat++) {
			if (beat == 2)
				t.add(0, {0xB0, 111, 0});
			t.add(0, {0x90, uint8_t(60 + beat), 100});
			t.add(480, {0x80, uint8_t(60 + beat), 0});
		}
		std::vector<uint8_t> bytes = file.bytes();
		song = (folder.path / L"song.mid").wstring();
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

void declares_midi_files() {
	std::string error;
	std::optional<plugin_description> plugin = read_plugin(plugin_folder / L"midi.dll", error);
	CHECK(plugin.has_value());
	if (!plugin)
		return;
	CHECK(plugin->name == "MIDI");
	CHECK(plugin->extensions == std::vector<std::string>({"mid", "midi", "rmi", "kar"}));
	CHECK(plugin->patterns.size() == 2 && plugin->patterns[0].file_offset == 0 && plugin->patterns[0].bytes == "MThd");
	CHECK(plugin->patterns.size() == 2 && plugin->patterns[1].file_offset == 8 && plugin->patterns[1].bytes == "RMID");

	// The settings with values, then where the group of compatibility settings starts
	std::vector<std::string> ids;
	for (const plugin_setting& s : plugin->settings.settings) {
		if (has_value(s))
			ids.push_back(s.id);
	}
	CHECK(ids == std::vector<std::string>({"sound_set", "exact_timing", "default_articulation", "any_drum_kit"}));
	const std::vector<plugin_setting>& settings = plugin->settings.settings;
	CHECK(settings.size() == 6 && settings[3].kind == msg::group && settings[3].label == "Compatibility");
}

void plays_a_song_to_its_end() {
	fixture f;
	f.p->open(f.song, 0, "midi");
	CHECK(f.p->handler() == "midi");
	CHECK(f.wait_until([&] { return f.p->ended(); }, 15));
	CHECK(f.p->duration() > 2 && f.p->duration() < 12);

	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, ui_string(str::media_info::plugin)) == L"MIDI");
	CHECK(info && field(info->file, L"Format") == L"MIDI file, format 1");
	CHECK(info && field(info->file, L"Loop") == L"From 1.000 s to 2.000 s");
	CHECK(info && field(info->tags, L"Title") == L"Test song");
	CHECK(f.p->statistics().audio_decoded > 0);
}

void a_sound_set_that_cant_be_read_is_reported() {
	fixture f;
	f.p->set_plugin_settings({{"midi", {{"sound_set", to_utf8((f.folder.path / L"missing.dls").wstring())}}}});
	f.p->open(f.song, 0, "midi");
	CHECK(f.wait_until([&] { return f.p->title().find(L"missing.dls can't be read") != std::wstring::npos; }, 4));
}

// After the end at 2 s the song goes on at its loop start at 1 s by itself
void repeats_from_the_loop_start_without_a_gap() {
	fixture f;
	f.p->set_repeat(true);
	f.p->open(f.song, 0, "midi");
	CHECK(f.wait_until([&] { return f.p->has_media(); }, 4));
	Sleep(2800);
	CHECK(!f.p->ended());
	double position = f.p->position();
	CHECK(position > 1 && position < 2);
	CHECK(f.p->statistics().audio_gaps == 0);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: midi_plugin_test <folder holding midi.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"declares_midi_files", declares_midi_files},
		{"plays_a_song_to_its_end", plays_a_song_to_its_end},
		{"a_sound_set_that_cant_be_read_is_reported", a_sound_set_that_cant_be_read_is_reported},
		{"repeats_from_the_loop_start_without_a_gap", repeats_from_the_loop_start_without_a_gap},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
