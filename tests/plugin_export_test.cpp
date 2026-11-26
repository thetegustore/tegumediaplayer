// Exporting the audio of a file a plugin plays: the plugin makes it in a process of its own, as the
// player's playback goes on. The plugin process is this program, run with plugin_host_argument.
//
//   plugin_export_test <folder holding tegu_test_plugin.dll>

#include "audio/capture_output.hpp"
#include "export/audio_export.hpp"
#include "export/ffmpeg_pcm_source.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "ui_strings.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <memory>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;

constexpr plugin_timeouts timeouts = {2000, 1500, 1000};

// A player with the test plugin in a hidden window, and a folder for the files it plays
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	std::unique_ptr<player> p;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		p = std::make_unique<player>(window, window, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		p->set_plugins(find_plugins(plugin_folder), executable, timeouts);
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	void open(const wchar_t* name, const char* mode, int sub_track = 0) {
		std::filesystem::path path = folder.path / name;
		test::write_text(path, std::string("TEGUTEST ") + mode);
		p->open(path.wstring(), 0, "tegu_test_plugin", sub_track);
		for (int i = 0; i < 400 && !p->has_media(); i++)
			Sleep(10);
		CHECK(p->has_media());
	}
};

struct everything {
	pcm_source::format format;
	std::vector<float> samples;
	export_metadata metadata;
};

std::optional<everything> read_all(player& p) {
	player::export_source_factory factory = p.export_source();
	CHECK(factory != nullptr);
	if (!factory)
		return std::nullopt;
	std::string error;
	std::unique_ptr<pcm_source> source = factory(error);
	CHECK(source != nullptr);
	if (!source) {
		std::fprintf(stderr, "%s\n", error.c_str());
		return std::nullopt;
	}
	everything result{source->pcm_format(), {}, source->metadata()};
	std::vector<float> chunk(1000 * size_t(result.format.channels));
	for (size_t read = 1; read > 0;) {
		CHECK(source->read(chunk.data(), 1000, read));
		result.samples.insert(result.samples.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(read) * result.format.channels);
	}
	return result;
}

float peak(const std::vector<float>& samples) {
	float result = 0;
	for (float s : samples)
		result = std::max(result, std::fabs(s));
	return result;
}

std::optional<std::string> tag_of(const export_metadata& metadata, std::string_view key) {
	for (const auto& [name, value] : metadata.tags) {
		if (name == key)
			return value;
	}
	return std::nullopt;
}

// The test plugin's tone lasts two seconds
void the_whole_audio_of_a_plugin_file_is_read() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	std::optional<everything> audio = read_all(*f.p);
	if (!audio)
		return;
	CHECK(audio->format.sample_rate == 48000 && audio->format.channels == 2);
	CHECK(std::abs(int(audio->samples.size() / 2) - 96000) <= 1024);
	CHECK(peak(audio->samples) > 0.1f);
	CHECK(tag_of(audio->metadata, "title") == "tone");
}

// The export plays apart from the playback, which goes on
void the_playback_goes_on_during_an_export() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	f.p->set_paused(true);
	CHECK(read_all(*f.p).has_value());
	CHECK(f.p->has_media() && !f.p->failed() && f.p->paused());
}

void a_sub_track_exports_its_own_song_and_artist() {
	fixture f;
	f.open(L"songs.tegutest", "songs", 1);
	std::optional<everything> audio = read_all(*f.p);
	if (!audio)
		return;
	CHECK(!audio->samples.empty());
	CHECK(tag_of(audio->metadata, "artist") == "Another Artist");
}

void a_plugin_files_audio_exports_to_a_file() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	player::export_source_factory factory = f.p->export_source();
	CHECK(factory != nullptr);
	if (!factory)
		return;
	std::string error;
	std::unique_ptr<pcm_source> source = factory(error);
	CHECK(source != nullptr);
	if (!source)
		return;
	std::filesystem::path path = f.folder.path / L"tone.flac";
	export_progress progress;
	CHECK(export_audio(*source, {find_export_format("flac"), 0, 0, 0}, path, progress).status == export_status::done);

	std::unique_ptr<ffmpeg_pcm_source> back = ffmpeg_pcm_source::open(path, -1, error);
	CHECK(back != nullptr);
	if (back) {
		CHECK(back->pcm_format().sample_rate == 48000 && back->pcm_format().channels == 2);
		CHECK(tag_of(back->metadata(), "title") == "tone");
	}
}

// The tone has a second audio track of a higher pitch, and the export takes the one that plays
void the_audio_track_that_plays_is_the_one_exported() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	std::optional<everything> first = read_all(*f.p);
	f.p->cycle_audio_track();
	std::wstring label = format_ui_string(str::audio_track::label, 2, 2);
	for (int i = 0; i < 400 && f.p->title().find(label) == std::wstring::npos; i++)
		Sleep(10);
	CHECK(f.p->title().find(label) != std::wstring::npos);
	std::optional<everything> second = read_all(*f.p);
	if (!first || !second)
		return;
	CHECK(first->samples.size() > 1000 && second->samples.size() > 1000);
	CHECK(!std::equal(first->samples.begin(), first->samples.begin() + 1000, second->samples.begin()));
}

void no_file_has_no_export_source() {
	fixture f;
	CHECK(f.p->export_source() == nullptr);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: plugin_export_test <folder holding tegu_test_plugin.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"the_whole_audio_of_a_plugin_file_is_read", the_whole_audio_of_a_plugin_file_is_read},
		{"the_playback_goes_on_during_an_export", the_playback_goes_on_during_an_export},
		{"a_sub_track_exports_its_own_song_and_artist", a_sub_track_exports_its_own_song_and_artist},
		{"a_plugin_files_audio_exports_to_a_file", a_plugin_files_audio_exports_to_a_file},
		{"the_audio_track_that_plays_is_the_one_exported", the_audio_track_that_plays_is_the_one_exported},
		{"no_file_has_no_export_source", no_file_has_no_export_source},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
