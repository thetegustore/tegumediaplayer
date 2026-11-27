// The FFmpeg plugin plays files as the player's built-in FFmpeg player does: the same samples, the
// same frames at the same times, the same description, the same loops and the same audio track. The
// plugin process is this program, run with plugin_host_argument. The audio goes to memory and the
// window stays hidden.
//
//   ffmpeg_plugin_test <folder holding ffmpeg.dll> <folder of the test media>

#include "audio/capture_output.hpp"
#include "export/ffmpeg_pcm_source.hpp"
#include "export/plugin_pcm_source.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "util/png_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <memory>
#include <optional>
#include <set>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;
std::filesystem::path media_folder;

constexpr plugin_timeouts timeouts = {4000, 3000, 1000, 1000};
constexpr char plugin_id[] = "ffmpeg";
constexpr int output_rate = 48000;

const wchar_t* const test_files[] = {L"tagged.m4a", L"tagged.opus", L"short.mkv", L"small_frames.adx", L"two_tracks.mka"};

std::wstring media(const wchar_t* name) {
	return (media_folder / name).wstring();
}

std::filesystem::path host_executable() {
	wchar_t executable[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, executable, MAX_PATH);
	return executable;
}

bool wait_until(const std::function<bool()>& done, double seconds) {
	for (int i = 0; i < int(seconds * 100); i++) {
		if (done())
			return true;
		Sleep(10);
	}
	return done();
}

// A player with the FFmpeg plugin in a hidden window, whose audio goes to memory
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	capture_output* output = nullptr;
	std::unique_ptr<player> p;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		auto capture = std::make_unique<capture_output>(audio_output::format{output_rate, 2, 3});
		output = capture.get();
		p = std::make_unique<player>(window, window, std::move(capture));
		p->set_plugins(find_plugins(plugin_folder), host_executable(), timeouts);
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	// Opens the file with the built-in player or the plugin, and waits until it plays
	void open(const wchar_t* name, const std::string& handler) {
		p->open(media(name), 0, handler);
		CHECK(wait_until([&] { return p->has_media(); }, 6));
	}
};

const std::string handlers[] = {ffmpeg_id, plugin_id};

struct everything {
	pcm_source::format format;
	std::vector<float> samples;
};

std::optional<everything> read_all(pcm_source& source) {
	everything result{source.pcm_format(), {}};
	std::vector<float> chunk(4096 * size_t(std::max(result.format.channels, 1)));
	for (;;) {
		size_t read = 0;
		if (!source.read(chunk.data(), 4096, read)) {
			std::fprintf(stderr, "  reading failed: %s\n", source.error().c_str());
			return std::nullopt;
		}
		if (read == 0)
			return result;
		result.samples.insert(result.samples.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(read) * result.format.channels);
	}
}

void each_file_decodes_to_the_same_samples() {
	std::vector<plugin_description> plugins = find_plugins(plugin_folder);
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;
	for (const wchar_t* name : test_files) {
		std::string error;
		std::unique_ptr<ffmpeg_pcm_source> builtin = ffmpeg_pcm_source::open(media(name), -1, error);
		std::unique_ptr<plugin_pcm_source> plugin = plugin_pcm_source::open(host_executable(), plugins.front(), {}, media(name), 0, -1, error);
		CHECK(builtin && plugin);
		if (!builtin || !plugin)
			continue;
		std::optional<everything> expected = read_all(*builtin);
		std::optional<everything> got = read_all(*plugin);
		CHECK(expected && got);
		if (!expected || !got)
			continue;
		CHECK(got->format.sample_rate == expected->format.sample_rate);
		CHECK(got->format.channels == expected->format.channels);
		CHECK(got->format.channel_mask == expected->format.channel_mask);
		CHECK(got->samples.size() == expected->samples.size());
		float worst = 0;
		for (size_t i = 0; i < std::min(got->samples.size(), expected->samples.size()); i++)
			worst = std::max(worst, std::fabs(got->samples[i] - expected->samples[i]));
		CHECK(worst == 0);
		if (worst != 0 || got->samples.size() != expected->samples.size())
			std::fprintf(stderr, "  %ls: %zu samples against %zu, off by %g\n", name, got->samples.size(), expected->samples.size(), double(worst));
	}
}

struct shown_frame {
	double time = NAN;
	pixel_image image;
};

// The frame shown after an exact seek to the time, while paused
shown_frame frame_after_seek(fixture& f, double time) {
	f.p->set_paused(true);
	f.p->seek(time, seek_mode::exact);
	CHECK(wait_until([&] { double shown = f.p->frame_time(); return shown <= time + 1e-6 && shown > time - 0.1; }, 4));
	Sleep(100); // the frame on screen settles
	shown_frame shown{f.p->frame_time(), {}};
	std::wstring path = (f.folder.path / L"frame.png").wstring();
	CHECK(f.p->save_frame(path));
	shown.image = read_png(path.c_str());
	return shown;
}

int largest_difference(const pixel_image& a, const pixel_image& b) {
	if (a.width != b.width || a.height != b.height || a.empty())
		return 256;
	int worst = 0;
	for (size_t i = 0; i < a.pixels.size(); i++) {
		for (int shift = 0; shift < 24; shift += 8)
			worst = std::max(worst, std::abs(int((a.pixels[i] >> shift) & 0xFF) - int((b.pixels[i] >> shift) & 0xFF)));
	}
	return worst;
}

void exact_seeks_show_the_same_frames() {
	constexpr double times[] = {0.0, 0.43, 1.0, 1.61};
	std::vector<shown_frame> expected;
	{
		fixture f;
		f.open(L"short.mkv", ffmpeg_id);
		for (double t : times)
			expected.push_back(frame_after_seek(f, t));
	}
	fixture f;
	f.open(L"short.mkv", plugin_id);
	for (size_t i = 0; i < std::size(times); i++) {
		shown_frame got = frame_after_seek(f, times[i]);
		CHECK(std::fabs(got.time - expected[i].time) < 1e-6);
		int difference = largest_difference(got.image, expected[i].image);
		CHECK(difference <= 2);
		if (difference > 2 || std::fabs(got.time - expected[i].time) >= 1e-6)
			std::fprintf(stderr, "  at %g: frame %g against %g, pixels off by %d\n", times[i], got.time, expected[i].time, difference);
	}
}

std::shared_ptr<const media_info> described(const wchar_t* name, const std::string& handler) {
	fixture f;
	f.open(name, handler);
	CHECK(wait_until([&] { return f.p->info() != nullptr; }, 2));
	return f.p->info();
}

void each_file_is_described_the_same() {
	for (const wchar_t* name : test_files) {
		std::shared_ptr<const media_info> expected = described(name, ffmpeg_id);
		std::shared_ptr<const media_info> got = described(name, plugin_id);
		CHECK(expected && got);
		if (!expected || !got)
			continue;

		// The plugin's description names the plugin, and lists the length where the player puts it
		auto file_fields = [](const std::vector<info_field>& fields) {
			std::set<std::pair<std::wstring, std::wstring>> set;
			for (const info_field& field : fields) {
				if (field.name != L"Plugin")
					set.insert({field.name, field.value});
			}
			return set;
		};
		CHECK(file_fields(got->file) == file_fields(expected->file));
		CHECK(got->tags == expected->tags);
		CHECK(got->chapters == expected->chapters);
		CHECK(got->streams.size() == expected->streams.size());
		for (size_t i = 0; i < std::min(got->streams.size(), expected->streams.size()); i++) {
			const stream_info& g = got->streams[i];
			const stream_info& e = expected->streams[i];
			CHECK(g.index == e.index && g.kind == e.kind && g.fields == e.fields);
			if (g.index != e.index || g.kind != e.kind || g.fields != e.fields)
				std::fprintf(stderr, "  %ls: stream %d (%ls) differs from stream %d (%ls)\n", name, g.index, g.kind.c_str(), e.index, e.kind.c_str());
		}
		CHECK(got->cover.width == expected->cover.width && got->cover.height == expected->cover.height);
	}
}

// The first sample above silence in the recording, which is where the file's audio starts
size_t first_sound(const std::vector<float>& samples) {
	for (size_t i = 0; i < samples.size(); i++) {
		if (std::fabs(samples[i]) > 1e-4f)
			return i / 2 * 2;
	}
	return samples.size();
}

// The output from the start of the file's audio, for the seconds, while repeat is on
std::vector<float> repeated_output(const std::string& handler, double seconds) {
	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.open(L"tagged.opus", handler);
	Sleep(DWORD((seconds + 0.5) * 1000));
	std::vector<float> recorded = f.output->stop_recording();
	CHECK(f.p->statistics().audio_gaps == 0);
	size_t start = first_sound(recorded);
	size_t count = size_t(seconds * output_rate) * 2;
	CHECK(recorded.size() >= start + count);
	if (recorded.size() < start + count)
		return {};
	return std::vector<float>(recorded.begin() + std::ptrdiff_t(start), recorded.begin() + std::ptrdiff_t(start + count));
}

// The file lasts half a second, so the output passes two joins
void repeat_plays_the_same_passes_without_a_gap() {
	constexpr double seconds = 1.2;
	std::vector<float> expected = repeated_output(ffmpeg_id, seconds);
	std::vector<float> got = repeated_output(plugin_id, seconds);
	CHECK(!expected.empty() && got.size() == expected.size());
	float worst = 0;
	for (size_t i = 0; i < std::min(got.size(), expected.size()); i++)
		worst = std::max(worst, std::fabs(got[i] - expected[i]));
	CHECK(worst < 1e-5f);
	if (worst >= 1e-5f)
		std::fprintf(stderr, "  the passes are off by %g\n", double(worst));
}

// Zero crossings of the left channel, as a tone's frequency
double frequency(const std::vector<float>& samples) {
	int crossings = 0;
	for (size_t i = 2; i < samples.size(); i += 2) {
		if ((samples[i - 2] < 0) != (samples[i] < 0))
			crossings++;
	}
	return double(crossings) / 2 / (double(samples.size() / 2) / output_rate);
}

// The file's first track is English at 440 Hz and its second Japanese at 880 Hz
void the_audio_track_in_the_users_language_plays() {
	for (const std::string& handler : handlers) {
		fixture f;
		f.p->set_audio_languages({"jpn"});
		f.output->start_recording();
		f.open(L"two_tracks.mka", handler);
		Sleep(800);
		std::vector<float> recorded = f.output->stop_recording();
		CHECK(f.p->title().find(L"[audio 2/2 jpn]") != std::wstring::npos);
		size_t start = first_sound(recorded);
		std::vector<float> sound(recorded.begin() + std::ptrdiff_t(std::min(start, recorded.size())), recorded.end());
		double hz = frequency(sound);
		CHECK(std::fabs(hz - 880) < 40);
		if (std::fabs(hz - 880) >= 40)
			std::fprintf(stderr, "  %s plays %g Hz\n", handler.c_str(), hz);
	}
}

// Turning hardware decoding off while a video plays goes on from the same place, decoded in software
void hardware_decoding_turns_off_while_playing() {
	fixture f;
	f.open(L"short.mkv", plugin_id);
	CHECK(wait_until([&] { return f.p->frame_time() > 0.3; }, 4));
	f.p->set_plugin_settings({{plugin_id, {{"hardware_decoding", "0"}}}});
	double previous = f.p->frame_time();
	bool rising = true;
	for (int i = 0; i < 80; i++) {
		Sleep(10);
		double now = f.p->frame_time();
		rising = rising && !(now < previous - 1e-6);
		previous = now;
	}
	CHECK(rising);
	CHECK(f.p->frame_time() > 0.8);
	CHECK(wait_until([&] { return !f.p->statistics().gpu_decoding; }, 2));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 3) {
		std::fprintf(stderr, "usage: ffmpeg_plugin_test <folder holding ffmpeg.dll> <folder of the test media>\n");
		return 2;
	}
	plugin_folder = argv[1];
	media_folder = argv[2];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"each_file_decodes_to_the_same_samples", each_file_decodes_to_the_same_samples},
		{"exact_seeks_show_the_same_frames", exact_seeks_show_the_same_frames},
		{"each_file_is_described_the_same", each_file_is_described_the_same},
		{"repeat_plays_the_same_passes_without_a_gap", repeat_plays_the_same_passes_without_a_gap},
		{"the_audio_track_in_the_users_language_plays", the_audio_track_in_the_users_language_plays},
		{"hardware_decoding_turns_off_while_playing", hardware_decoding_turns_off_while_playing},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
