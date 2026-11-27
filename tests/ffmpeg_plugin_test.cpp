// The FFmpeg plugin: the samples it decodes against a reference decoder, the frames it shows after
// seeks, loops joined to the sample, the audio track in the user's language and turning hardware
// decoding off. The plugin process is this program, run with plugin_host_argument. The audio goes to
// memory and the window stays hidden.
//
//   ffmpeg_plugin_test <folder of the test media>

#include "audio/capture_output.hpp"
#include "export/ffmpeg_pcm_source.hpp"
#include "export/plugin_pcm_source.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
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

using namespace tegu;

namespace {

std::filesystem::path media_folder;

constexpr plugin_timeouts timeouts = {4000, 3000, 1000, 1000};
constexpr const char* plugin_id = test::ffmpeg_plugin_id;
constexpr int output_rate = 48000;

const wchar_t* const test_files[] = {L"tagged.m4a", L"tagged.opus", L"short.mkv", L"small_frames.adx", L"two_tracks.mka"};

std::wstring media(const wchar_t* name) {
	return (media_folder / name).wstring();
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
		p->set_plugins(test::ffmpeg_plugin(), test::executable_path(), timeouts);
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	// Opens the file with the plugin, and waits until it plays
	void open(const wchar_t* name) {
		p->open(media(name), 0, plugin_id);
		CHECK(wait_until([&] { return p->has_media(); }, 6));
	}
};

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
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;
	for (const wchar_t* name : test_files) {
		std::string error;
		std::unique_ptr<ffmpeg_pcm_source> builtin = ffmpeg_pcm_source::open(media(name), -1, error);
		std::unique_ptr<plugin_pcm_source> plugin = plugin_pcm_source::open(test::executable_path(), plugins.front(), {}, media(name), 0, -1, error);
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

// short.mkv has 25 frames a second, so an exact seek shows the frame that starts at or before the
// time. The frames match those decoded in software, as hardware decoding may be off or missing.
void exact_seeks_show_the_frame_at_the_time() {
	constexpr double times[] = {0.0, 0.43, 1.0, 1.61};
	constexpr double frame_rate = 25;
	std::vector<shown_frame> software;
	{
		fixture f;
		f.p->set_plugin_settings({{plugin_id, {{"hardware_decoding", "0"}}}});
		f.open(L"short.mkv");
		for (double t : times)
			software.push_back(frame_after_seek(f, t));
	}
	fixture f;
	f.open(L"short.mkv");
	for (size_t i = 0; i < std::size(times); i++) {
		shown_frame got = frame_after_seek(f, times[i]);
		double expected_time = std::floor(times[i] * frame_rate + 1e-6) / frame_rate;
		CHECK(std::fabs(got.time - expected_time) < 1e-6);
		CHECK(std::fabs(software[i].time - expected_time) < 1e-6);
		int difference = largest_difference(got.image, software[i].image);
		CHECK(difference <= 2);
		if (difference > 2 || std::fabs(got.time - expected_time) >= 1e-6)
			std::fprintf(stderr, "  at %g: frame %g against %g, pixels off by %d from software\n", times[i], got.time, expected_time, difference);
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

// The file lasts half a second at the output's rate, so the output passes two joins. Each pass plays
// the same samples as the first, as long as the reference decoder says the file is.
void repeat_plays_the_same_passes_without_a_gap() {
	std::string error;
	std::unique_ptr<ffmpeg_pcm_source> reference = ffmpeg_pcm_source::open(media(L"tagged.opus"), -1, error);
	std::optional<everything> all = reference ? read_all(*reference) : std::nullopt;
	CHECK(all && all->format.sample_rate == output_rate && all->format.channels > 0);
	if (!all || all->format.sample_rate != output_rate || all->format.channels <= 0)
		return;
	size_t pass = all->samples.size() / size_t(all->format.channels) * 2; // in the output's stereo samples

	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.open(L"tagged.opus");
	Sleep(1700);
	std::vector<float> recorded = f.output->stop_recording();
	CHECK(f.p->statistics().audio_gaps == 0);
	size_t start = first_sound(recorded);
	CHECK(recorded.size() >= start + 3 * pass);
	if (recorded.size() < start + 3 * pass)
		return;
	float worst = 0;
	for (size_t i = 0; i < 2 * pass; i++)
		worst = std::max(worst, std::fabs(recorded[start + pass + i] - recorded[start + i]));
	CHECK(worst < 1e-5f);
	if (worst >= 1e-5f)
		std::fprintf(stderr, "  the passes are off by %g\n", double(worst));
}

// The loop test files hold a stereo sweep at 48 kHz that loops from sample 9000 to the sample before
// 21000, as tools/make_loop_media.py makes them
constexpr size_t loop_start = 9000;
constexpr size_t loop_end = 21000;

struct loop_file {
	const wchar_t* name;
	size_t end; // the first sample after the loop
};

const loop_file loop_files[] = {
	{L"loop.ogg", loop_end},
	{L"loop.opus", loop_end},
	{L"loop.flac", loop_end},
	{L"loop_to_end.flac", 28800},
	{L"loop.wav", loop_end},
	{L"loop.adx", loop_end},
};

// The loop's start is decoded from the file's start, as the reference is, so even lossy codecs give
// the same samples
constexpr float loop_tolerance = 1e-6f;

// The whole file, decoded by the reference decoder
std::vector<float> reference_samples(const wchar_t* name) {
	std::string error;
	std::unique_ptr<ffmpeg_pcm_source> source = ffmpeg_pcm_source::open(media(name), -1, error);
	CHECK(source != nullptr);
	if (!source)
		return {};
	std::optional<everything> all = read_all(*source);
	return all ? all->samples : std::vector<float>();
}

// Where in the recording the frames of the reference from the frame on begin, as the recording starts
// with silence
std::optional<size_t> find_in_recording(const std::vector<float>& recording, const std::vector<float>& reference, size_t from_frame) {
	constexpr size_t probe = 512;
	if (reference.size() < (from_frame + probe) * 2)
		return std::nullopt;
	std::optional<size_t> best;
	double best_sum = 1e-3;
	for (size_t at = 0; at + probe * 2 <= recording.size(); at += 2) {
		double sum = 0;
		for (size_t i = 0; i < probe * 2 && sum < best_sum; i++)
			sum += std::fabs(recording[at + i] - reference[from_frame * 2 + i]) / (probe * 2);
		if (sum < best_sum) {
			best_sum = sum;
			best = at;
		}
	}
	return best;
}

// What playing from the frame should give with repeat on: on to the loop's end, then the loop twice
std::vector<float> looped(const std::vector<float>& reference, size_t from_frame, size_t start, size_t end) {
	std::vector<float> expected(reference.begin() + std::ptrdiff_t(from_frame * 2), reference.begin() + std::ptrdiff_t(end * 2));
	for (int pass = 0; pass < 2; pass++)
		expected.insert(expected.end(), reference.begin() + std::ptrdiff_t(start * 2), reference.begin() + std::ptrdiff_t(end * 2));
	return expected;
}

// Compares the recording from the offset with what was expected, and reports where it differs most
bool plays_as_expected(const std::vector<float>& recording, size_t offset, const std::vector<float>& expected, float tolerance, const wchar_t* name) {
	if (recording.size() < offset + expected.size()) {
		std::fprintf(stderr, "  %ls: recorded %zu samples from %zu, needs %zu\n", name, recording.size() - offset, offset, expected.size());
		return false;
	}
	float worst = 0;
	size_t worst_at = 0;
	size_t first_off = expected.size();
	for (size_t i = 0; i < expected.size(); i++) {
		float difference = std::fabs(recording[offset + i] - expected[i]);
		if (difference > tolerance && first_off == expected.size())
			first_off = i / 2;
		if (difference > worst) {
			worst = difference;
			worst_at = i / 2;
		}
	}
	if (worst > tolerance)
		std::fprintf(stderr, "  %ls: off by %g at frame %zu of %zu, first off at frame %zu\n", name, double(worst), worst_at, expected.size() / 2, first_off);
	return worst <= tolerance;
}

// With repeat on, each file plays to its loop's end and then the loop, joined to the sample
void each_loop_joins_to_the_sample() {
	for (const loop_file& file : loop_files) {
		std::vector<float> reference = reference_samples(file.name);
		fixture f;
		f.p->set_repeat(true);
		f.output->start_recording();
		f.open(file.name);
		Sleep(2200);
		std::vector<float> recording = f.output->stop_recording();
		std::optional<size_t> offset = find_in_recording(recording, reference, 0);
		CHECK(offset.has_value());
		if (offset)
			CHECK(plays_as_expected(recording, *offset, looped(reference, 0, loop_start, file.end), loop_tolerance, file.name));
		CHECK(f.p->statistics().audio_gaps == 0);
	}
}

// A seek into the loop goes on looping, here an exact seek from the open
void a_seek_into_the_loop_goes_on_looping() {
	constexpr size_t seek_frame = 14400; // 0.3 s
	std::vector<float> reference = reference_samples(L"loop.flac");
	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.p->open(media(L"loop.flac"), double(seek_frame) / output_rate, plugin_id);
	CHECK(wait_until([&] { return f.p->has_media(); }, 6));
	Sleep(1500);
	std::vector<float> recording = f.output->stop_recording();
	std::optional<size_t> offset = find_in_recording(recording, reference, seek_frame);
	CHECK(offset.has_value());
	if (offset)
		CHECK(plays_as_expected(recording, *offset, looped(reference, seek_frame, loop_start, loop_end), loop_tolerance, L"loop.flac after a seek"));
}

// Turning repeat off after the first join ends the file at the end of the pass that plays
void turning_repeat_off_ends_at_the_end_of_the_pass() {
	std::vector<float> reference = reference_samples(L"loop.flac");
	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.open(L"loop.flac");
	Sleep(700); // past the first join, at 0.44 s
	f.p->set_repeat(false);
	CHECK(wait_until([&] { return f.p->ended(); }, 4));
	Sleep(200);
	std::vector<float> recording = f.output->stop_recording();
	std::optional<size_t> offset = find_in_recording(recording, reference, 0);
	CHECK(offset.has_value());
	if (!offset)
		return;

	// The sound stops at a loop's end, after some number of passes. The sweep's last samples before
	// the end can be near silence, so the end found may come a few frames early.
	size_t last = recording.size();
	while (last > *offset && std::fabs(recording[last - 1]) < 1e-6f)
		last--;
	size_t played = (last - *offset) / 2;
	size_t length = loop_end - loop_start;
	size_t past = played > loop_end ? (played - loop_end) % length : 0;
	bool at_a_loop_end = played > loop_end && (past == 0 || length - past <= 4);
	CHECK(at_a_loop_end);
	if (!at_a_loop_end)
		std::fprintf(stderr, "  played %zu frames, which isn't the end of a pass\n", played);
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
	fixture f;
	f.p->set_audio_languages({"jpn"});
	f.output->start_recording();
	f.open(L"two_tracks.mka");
	Sleep(800);
	std::vector<float> recorded = f.output->stop_recording();
	CHECK(f.p->title().find(L"[audio 2/2 jpn]") != std::wstring::npos);
	size_t start = first_sound(recorded);
	std::vector<float> sound(recorded.begin() + std::ptrdiff_t(std::min(start, recorded.size())), recorded.end());
	double hz = frequency(sound);
	CHECK(std::fabs(hz - 880) < 40);
	if (std::fabs(hz - 880) >= 40)
		std::fprintf(stderr, "  plays %g Hz\n", hz);
}

// Turning hardware decoding off while a video plays goes on from the same place, decoded in software
void hardware_decoding_turns_off_while_playing() {
	fixture f;
	f.open(L"short.mkv");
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
	if (argc != 2) {
		std::fprintf(stderr, "usage: ffmpeg_plugin_test <folder of the test media>\n");
		return 2;
	}
	media_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"each_file_decodes_to_the_same_samples", each_file_decodes_to_the_same_samples},
		{"exact_seeks_show_the_frame_at_the_time", exact_seeks_show_the_frame_at_the_time},
		{"repeat_plays_the_same_passes_without_a_gap", repeat_plays_the_same_passes_without_a_gap},
		{"the_audio_track_in_the_users_language_plays", the_audio_track_in_the_users_language_plays},
		{"hardware_decoding_turns_off_while_playing", hardware_decoding_turns_off_while_playing},
		{"each_loop_joins_to_the_sample", each_loop_joins_to_the_sample},
		{"a_seek_into_the_loop_goes_on_looping", a_seek_into_the_loop_goes_on_looping},
		{"turning_repeat_off_ends_at_the_end_of_the_pass", turning_repeat_off_ends_at_the_end_of_the_pass},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
