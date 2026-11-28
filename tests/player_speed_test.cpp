// Playing at another speed than the media's own: the position follows the speed, with the audio
// playing through without gaps, keeping its pitch or following the speed. The audio goes to memory
// and the window stays hidden.
//
//   player_speed_test <media file with video and audio, at least 2 seconds long>

#include "audio/capture_output.hpp"
#include "player/clock.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/tone_frequency.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>

using namespace tegu;

namespace {

std::wstring media;

// What playing the media from its start at the speed gave
struct playing {
	double rate = NAN; // media seconds that passed for each second
	playback_statistics stats;
	float loudest = 0; // of the audio played meanwhile
	double frequency = 0; // of the media's tone as it played
};

audio_conversion with_keep_pitch(bool keep) {
	audio_conversion conversion;
	conversion.keep_pitch = keep;
	return conversion;
}

// Plays the media in a player in a hidden window for a while
playing play(double speed, bool keep_pitch) {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	playing result;
	{
		auto output = std::make_unique<capture_output>(audio_output::format{48000, 2, 3});
		capture_output* audio = output.get();
		player p(window, window, std::move(output));
		test::use_ffmpeg_plugin(p);
		p.set_conversion(with_keep_pitch(keep_pitch));
		p.set_speed(speed);
		p.open(media, 0, test::ffmpeg_plugin_id);
		for (int i = 0; i < 300 && !(p.has_media() && p.position() > 0.05); i++)
			Sleep(10);
		audio->start_recording();
		double start = p.position();
		double start_time = clock_time();
		Sleep(400);
		result.rate = (p.position() - start) / (clock_time() - start_time);
		result.stats = p.statistics();
		std::vector<float> recording = audio->stop_recording();
		for (float sample : recording)
			result.loudest = std::max(result.loudest, std::abs(sample));
		result.frequency = test::tone_frequency(recording, 2, 0, 48000);
	}
	DestroyWindow(window);
	return result;
}

void the_position_follows_the_speed() {
	for (bool keep_pitch : {true, false}) {
		CHECK(std::fabs(play(1, keep_pitch).rate - 1) < 0.15);
		CHECK(std::fabs(play(2, keep_pitch).rate - 2) < 0.3);
		CHECK(std::fabs(play(0.5, keep_pitch).rate - 0.5) < 0.1);
	}
}

void audio_plays_without_gaps_at_another_speed() {
	for (bool keep_pitch : {true, false}) {
		for (double speed : {0.37, 1.5, 3.3}) {
			playing p = play(speed, keep_pitch);
			CHECK(p.loudest > 0.01f);
			CHECK(p.stats.audio_gaps == 0);
		}
	}
}

// At twice the speed the media's tone keeps its frequency with keep pitch, and doubles without it
void the_pitch_stays_with_keep_pitch() {
	double own = play(1, true).frequency;
	CHECK(own > 50);
	CHECK(std::fabs(play(2, true).frequency / own - 1) < 0.01);
	CHECK(std::fabs(play(2, false).frequency / own - 2) < 0.02);
}

// The largest difference between neighboring samples of the first of two channels
float largest_step(const std::vector<float>& samples) {
	float largest = 0;
	for (size_t i = 2; i < samples.size(); i += 2)
		largest = std::max(largest, std::fabs(samples[i] - samples[i - 2]));
	return largest;
}

// The media's tone goes on smoothly through changes of speed, with no samples skipped
void a_change_of_speed_skips_no_audio(bool keep_pitch) {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		auto output = std::make_unique<capture_output>(audio_output::format{48000, 2, 3});
		capture_output* audio = output.get();
		player p(window, window, std::move(output));
		test::use_ffmpeg_plugin(p);
		p.set_conversion(with_keep_pitch(keep_pitch));
		p.open(media, 0, test::ffmpeg_plugin_id);
		for (int i = 0; i < 300 && !(p.has_media() && p.position() > 0.05); i++)
			Sleep(10);
		audio->start_recording();
		Sleep(200);
		float steady = largest_step(audio->stop_recording());

		audio->start_recording();
		for (double speed : {1.25, 1.0, 0.8, 1.0, 1.25, 1.0, 0.8, 1.0}) {
			p.set_speed(speed);
			Sleep(80);
		}
		float changing = largest_step(audio->stop_recording());

		// The tone's own steps grow with its pitch, to 1.25 times, when the pitch follows the speed
		CHECK(steady > 0.001f);
		CHECK(changing < (keep_pitch ? 1.1f : 1.5f) * steady);
	}
	DestroyWindow(window);
}

void a_change_of_speed_skips_no_audio_with_keep_pitch() {
	a_change_of_speed_skips_no_audio(true);
}

void a_change_of_speed_skips_no_audio_without_keep_pitch() {
	a_change_of_speed_skips_no_audio(false);
}

// Seconds from one position to a later one, in media that repeats every period seconds
double ahead(double from, double to, double period) {
	double d = std::fmod(to - from, period);
	return d < 0 ? d + period : d;
}

// What playing the media on repeat at one speed and then another gave, shortly after the change
struct changed {
	double rate = NAN;      // media seconds that passed for each second
	double video_lag = NAN; // seconds between the shown frame and the position
};

changed change_speed(double from, double to, int hold_ms) {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	changed result;
	{
		player p(window, window, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		test::use_ffmpeg_plugin(p);
		p.set_repeat(true);
		p.open(media, 0, test::ffmpeg_plugin_id);
		for (int i = 0; i < 300 && !(p.has_media() && p.position() > 0.05); i++)
			Sleep(10);
		p.set_speed(from);
		Sleep(hold_ms);
		p.set_speed(to);
		Sleep(300);

		double period = p.duration();
		double start = p.position();
		double start_time = clock_time();
		Sleep(300);
		double position = p.position();
		result.rate = ahead(start, position, period) / (clock_time() - start_time);
		double lag = ahead(p.frame_time(), position, period);
		result.video_lag = std::min(lag, period - lag);
	}
	DestroyWindow(window);
	return result;
}

void a_change_from_a_very_low_speed_is_heard_at_once() {
	CHECK(std::fabs(change_speed(0.01, 1, 300).rate - 1) < 0.15);
}

void video_catches_up_after_a_very_high_speed() {
	CHECK(change_speed(100, 1, 1000).video_lag < 0.2);
}

void a_speed_that_isnt_above_0_is_ignored() {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		player p(window, window, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		p.set_speed(3);
		p.set_speed(0);
		p.set_speed(-1);
		p.set_speed(NAN);
		p.set_speed(INFINITY);
		CHECK(p.speed() == 3);
	}
	DestroyWindow(window);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: player_speed_test <media file with video and audio, at least 2 seconds long>\n");
		return 2;
	}
	media = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"the_position_follows_the_speed", the_position_follows_the_speed},
		{"audio_plays_without_gaps_at_another_speed", audio_plays_without_gaps_at_another_speed},
		{"the_pitch_stays_with_keep_pitch", the_pitch_stays_with_keep_pitch},
		{"a_change_of_speed_skips_no_audio_with_keep_pitch", a_change_of_speed_skips_no_audio_with_keep_pitch},
		{"a_change_of_speed_skips_no_audio_without_keep_pitch", a_change_of_speed_skips_no_audio_without_keep_pitch},
		{"a_change_from_a_very_low_speed_is_heard_at_once", a_change_from_a_very_low_speed_is_heard_at_once},
		{"video_catches_up_after_a_very_high_speed", video_catches_up_after_a_very_high_speed},
		{"a_speed_that_isnt_above_0_is_ignored", a_speed_that_isnt_above_0_is_ignored},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
