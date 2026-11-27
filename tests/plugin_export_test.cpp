// Exporting the audio of a file a plugin plays: the plugin makes it in a process of its own, as the
// player's playback goes on. The plugin process is this program, run with plugin_host_argument.
//
//   plugin_export_test <folder holding tegu_test_plugin.dll>

#include "audio/capture_output.hpp"
#include "export/audio_export.hpp"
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
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <thread>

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

// A tag the plugin gives a key exports under the key, and one without exports under its name
void a_tag_exports_under_its_key() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	std::optional<everything> audio = read_all(*f.p);
	if (!audio)
		return;
	CHECK(tag_of(audio->metadata, "album_artist") == "Test Album Artist");
	CHECK(!tag_of(audio->metadata, "album artist"));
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

// The format of the test plugin's encoder with the ID, as the player lists it
std::optional<export_format> test_format(player& p, std::string_view id) {
	for (export_format& format : p.export_formats()) {
		if (format.format.id == id)
			return format;
	}
	return std::nullopt;
}

std::unique_ptr<pcm_source> export_source_of(player& p) {
	player::export_source_factory factory = p.export_source();
	CHECK(factory != nullptr);
	if (!factory)
		return nullptr;
	std::string error;
	std::unique_ptr<pcm_source> source = factory(error);
	CHECK(source != nullptr);
	if (!source)
		std::fprintf(stderr, "%s\n", error.c_str());
	return source;
}

size_t files_in(const std::filesystem::path& folder) {
	return size_t(std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator()));
}

// A sine that lasts ten minutes, longer than any of the tests waits for
class long_source final : public pcm_source {
public:
	format pcm_format() const override { return {48000, 2, usual_layout(2)}; }
	double duration() const override { return 600; }
	const export_metadata& metadata() const override { return m_metadata; }
	std::string error() const override { return {}; }

	bool read(float* out, size_t frames, size_t& read) override {
		read = std::min(frames, 600 * 48000 - m_position);
		for (size_t i = 0; i < read * 2; i++)
			out[i] = 0.5f * float(std::sin(double(m_position + i / 2) * 0.05));
		m_position += read;
		return true;
	}

private:
	export_metadata m_metadata;
	size_t m_position = 0;
};

// The encoder role's formats come with the plugin, in the player's list of export formats
void a_plugins_encoder_adds_its_formats() {
	fixture f;
	std::optional<export_format> raw = test_format(*f.p, "teguraw");
	CHECK(raw.has_value());
	if (!raw)
		return;
	CHECK(raw->format.name == "Tegu raw" && raw->format.extension == "tgraw");
	CHECK(raw->format.max_channels == 2 && !raw->format.holds_tags && !raw->format.holds_cover);
	CHECK(raw->format.qualities.size() == 1);
	CHECK(test_format(*f.p, "tegucrash").has_value() && test_format(*f.p, "tegufail").has_value());
}

// teguraw writes the samples as they come
void a_plugin_files_audio_exports_through_a_plugins_encoder() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	std::optional<everything> audio = read_all(*f.p);
	std::unique_ptr<pcm_source> source = export_source_of(*f.p);
	std::optional<export_format> raw = test_format(*f.p, "teguraw");
	CHECK(raw.has_value());
	if (!audio || !source || !raw)
		return;
	std::filesystem::path path = f.folder.path / L"tone.tgraw";
	export_progress progress;
	export_result result = export_audio(*source, {*raw}, path, progress);
	CHECK(result.status == export_status::done);
	if (result.status != export_status::done) {
		std::fprintf(stderr, "%s\n", result.error.c_str());
		return;
	}
	std::string bytes = test::read_text(path);
	CHECK(bytes.size() == audio->samples.size() * sizeof(float));
	CHECK(bytes.size() >= sizeof(float) * 1000 && std::memcmp(bytes.data(), audio->samples.data(), sizeof(float) * 1000) == 0);
}

// The encoder's process crashes at the first samples, and the export fails with no file left
void an_encoder_that_crashes_fails_the_export_and_leaves_no_file() {
	fixture f;
	std::optional<export_format> crash = test_format(*f.p, "tegucrash");
	CHECK(crash.has_value());
	if (!crash)
		return;
	long_source source;
	export_progress progress;
	export_result result = export_audio(source, {*crash}, f.folder.path / L"crash.tgcrash", progress);
	CHECK(result.status == export_status::failed && !result.error.empty());
	CHECK(files_in(f.folder.path) == 0);
}

// The encoder reports an error of its own, which the export gives
void an_encoder_that_fails_gives_its_reason() {
	fixture f;
	std::optional<export_format> fail = test_format(*f.p, "tegufail");
	CHECK(fail.has_value());
	if (!fail)
		return;
	long_source source;
	export_progress progress;
	export_result result = export_audio(source, {*fail}, f.folder.path / L"fail.tgfail", progress);
	CHECK(result.status == export_status::failed);
	CHECK(result.error.find("the test encoder says no") != std::string::npos);
	CHECK(files_in(f.folder.path) == 0);
}

// A cancel in the middle of the export stops it, and the file it wrote goes
void a_cancel_during_an_export_leaves_no_file() {
	fixture f;
	std::optional<export_format> raw = test_format(*f.p, "teguraw");
	CHECK(raw.has_value());
	if (!raw)
		return;
	long_source source;
	export_progress progress;
	std::thread canceler([&] {
		while (!(progress.fraction > 0))
			Sleep(1);
		progress.cancel = true;
	});
	export_result result = export_audio(source, {*raw}, f.folder.path / L"canceled.tgraw", progress);
	canceler.join();
	CHECK(result.status == export_status::canceled);
	CHECK(files_in(f.folder.path) == 0);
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
		{"a_tag_exports_under_its_key", a_tag_exports_under_its_key},
		{"the_playback_goes_on_during_an_export", the_playback_goes_on_during_an_export},
		{"a_sub_track_exports_its_own_song_and_artist", a_sub_track_exports_its_own_song_and_artist},
		{"a_plugins_encoder_adds_its_formats", a_plugins_encoder_adds_its_formats},
		{"a_plugin_files_audio_exports_through_a_plugins_encoder", a_plugin_files_audio_exports_through_a_plugins_encoder},
		{"an_encoder_that_crashes_fails_the_export_and_leaves_no_file", an_encoder_that_crashes_fails_the_export_and_leaves_no_file},
		{"an_encoder_that_fails_gives_its_reason", an_encoder_that_fails_gives_its_reason},
		{"a_cancel_during_an_export_leaves_no_file", a_cancel_during_an_export_leaves_no_file},
		{"the_audio_track_that_plays_is_the_one_exported", the_audio_track_that_plays_is_the_one_exported},
		{"no_file_has_no_export_source", no_file_has_no_export_source},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
