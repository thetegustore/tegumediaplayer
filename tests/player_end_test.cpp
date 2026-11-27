// The end of a file plays to its last sample, through the resampler and an output that holds a
// device's buffer, and repeat loops the file without a gap. The audio goes to memory and the window
// stays hidden.

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "support/wav_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <memory>
#include <vector>

using namespace tegu;

namespace {

// An odd rate, so the resampler holds back samples at the end, as with most files a device doesn't
// play at their own rate
constexpr int file_rate = 8012;
constexpr double file_seconds = 0.5;
constexpr int output_rate = 48000;

// As long as a shared WASAPI output's
constexpr double output_buffer = 0.04;

// A square wave at half of full scale, which is never near silence
std::string square_wave_file() {
	std::vector<int16_t> samples(size_t(file_seconds * file_rate));
	for (size_t i = 0; i < samples.size(); i++)
		samples[i] = (i / 20) % 2 ? 16384 : -16384;
	return test::wav_file(file_rate, samples);
}

struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	capture_output* audio = nullptr; // the player's
	std::unique_ptr<player> p;
	std::wstring file;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		auto output = std::make_unique<capture_output>(audio_output::format{output_rate, 2, 3}, output_buffer);
		audio = output.get();
		p = std::make_unique<player>(window, window, std::move(output));
		test::use_ffmpeg_plugin(*p);
		file = (folder.path / L"square.wav").wstring();
		test::write_text(file, square_wave_file());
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

// Frames of the left channel from the first to the last that sounds, louder than a quarter of full
// scale
size_t sounding_frames(const std::vector<float>& samples) {
	size_t first = 0, last = 0;
	bool found = false;
	for (size_t i = 0; i < samples.size(); i += 2) {
		if (std::fabs(samples[i]) > 0.25f) {
			first = found ? first : i / 2;
			last = i / 2;
			found = true;
		}
	}
	return found ? last - first + 1 : 0;
}

void the_last_sample_plays_before_the_end() {
	fixture f;
	f.audio->start_recording();
	f.p->open(f.file, 0, test::ffmpeg_plugin_id);
	CHECK(f.wait_until([&] { return f.p->ended(); }, 4));
	Sleep(200);
	std::vector<float> heard = f.audio->stop_recording();

	// Within a millisecond, for the resampler's rounding at either end
	double seconds = double(sounding_frames(heard)) / output_rate;
	CHECK(std::fabs(seconds - file_seconds) < 0.001);
}

// While repeat is on, the source reads the file again at its end, and no silence comes between
void repeat_loops_without_a_gap() {
	fixture f;
	f.p->set_repeat(true);
	f.audio->start_recording();
	f.p->open(f.file, 0, test::ffmpeg_plugin_id);
	CHECK(f.wait_until([&] { return f.p->position() > 0; }, 4)); // the plugin's process starts first
	Sleep(1700);
	std::vector<float> heard = f.audio->stop_recording();
	CHECK(!f.p->ended());

	// A few quiet frames at each edge of the wave as the resampler smooths it, and none for longer
	size_t first = 0;
	while (first < heard.size() && std::fabs(heard[first]) <= 0.25f)
		first += 2;
	size_t longest = 0;
	size_t run = 0;
	for (size_t i = first; i < heard.size(); i += 2) {
		run = std::fabs(heard[i]) > 0.25f ? 0 : run + 1;
		longest = std::max(longest, run);
	}
	CHECK(first < heard.size());
	CHECK((heard.size() - first) / 2 > size_t(3 * file_seconds * output_rate)); // three passes at least
	CHECK(longest < 8);
}

// The reader has queued several passes by then, which must not play after repeat turns off
void turning_repeat_off_ends_the_pass_that_plays() {
	fixture f;
	f.p->set_repeat(true);
	f.audio->start_recording();
	f.p->open(f.file, 0, test::ffmpeg_plugin_id);
	Sleep(1200);
	f.p->set_repeat(false);
	CHECK(f.wait_until([&] { return f.p->ended(); }, 6));
	Sleep(200);
	std::vector<float> heard = f.audio->stop_recording();

	// Whole passes, and no more than the one the toggle fell in. The output's buffer may play the
	// first few milliseconds of the next pass.
	double seconds = double(sounding_frames(heard)) / output_rate;
	double passes = std::round(seconds / file_seconds);
	CHECK(passes >= 1 && passes <= 3);
	CHECK(std::fabs(seconds - passes * file_seconds) < 0.06);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"the_last_sample_plays_before_the_end", the_last_sample_plays_before_the_end},
		{"repeat_loops_without_a_gap", repeat_loops_without_a_gap},
		{"turning_repeat_off_ends_the_pass_that_plays", turning_repeat_off_ends_the_pass_that_plays},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
