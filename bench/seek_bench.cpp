// Measures how fast a file opens and seeks, through the player's public interface. The player
// renders into a hidden window.
//
// Paused seeks wait for the frame at the target to show. Playing seeks wait until the position
// passes the target. The file must be longer than a few seconds.
//
//   tegu_seek_bench <file>                              timings
//   tegu_seek_bench <file> --plugin <folder>            timings with the FFmpeg plugin in the folder,
//                                                       which plays in this program's process
//   tegu_seek_bench <file> --snapshot <seconds> <png>   writes the frame at <seconds> to a PNG file
//   tegu_seek_bench <file> --view <png> <ico>           writes what the window shows, with the
//                                                       icon as the picture for files without video
//   tegu_seek_bench <file> --memory                     memory use with no file, playing and closed

#include "app/icon_pixels.hpp"
#include "audio/capture_output.hpp"
#include "memory_report.hpp"
#include "player/clock.hpp"
#include "player/player.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_host.hpp"
#include "reference_audio.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace tegu;

namespace {

// Waits a millisecond with a high-resolution timer. Raising the process's timer resolution instead
// would also shorten the sleeps of FFmpeg's GPU decoder in this process, which the player and the
// plugin processes don't raise, so the timings wouldn't be the player's.
void wait_a_millisecond() {
	static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	LARGE_INTEGER due = {};
	due.QuadPart = -10000; // in 100 ns units, relative
	if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
		WaitForSingleObject(timer, INFINITE);
	else
		Sleep(1);
}

// Runs the message loop until done() holds. Returns the seconds it took, or NAN after timeout.
double wait_until(const std::function<bool()>& done, double timeout) {
	double start = clock_time();
	for (;;) {
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
		if (done())
			return clock_time() - start;
		if (clock_time() - start > timeout)
			return NAN;
		wait_a_millisecond();
	}
}

// Seeks while paused. Returns the seconds until a new frame shows, or NAN after timeout. A target on
// the frame already shown also times out. Fast seeks take under 300 ms even in files with sparse
// keyframes, so their timeout stays short.
double paused_seek(player& p, double target, seek_mode mode) {
	double before = p.frame_time();
	p.seek(target, mode);
	return wait_until([&] {
		double shown = p.frame_time();
		return !std::isnan(shown) && shown != before;
	}, mode == seek_mode::fast ? 0.3 : 5);
}

struct timings {
	std::vector<double> values;
	int failures = 0;

	void add(double seconds) {
		if (std::isnan(seconds))
			failures++;
		else
			values.push_back(seconds);
	}

	void print(const char* name) {
		std::sort(values.begin(), values.end());
		if (values.empty()) {
			std::printf("%-28s no results, %d timed out\n", name, failures);
			return;
		}
		auto at = [&](double q) { return values[size_t(q * double(values.size() - 1) + 0.5)] * 1000; };
		std::printf("%-28s min %6.1f  median %6.1f  p95 %6.1f  max %6.1f ms  (%zu runs, %d timed out)\n", name, at(0), at(0.5), at(0.95), at(1), values.size(), failures);
	}
};

// The audio played across a loop must be the file's end followed by its start, sample for sample.
// Prints the largest difference on each side of the loop, and when the start doesn't match, how
// far off it lands. Played_from is the position when the recording started.
void check_loop_audio(const std::vector<float>& played, const reference_audio& ref, double played_from) {
	size_t ch = size_t(ref.format.channels);
	int64_t played_frames = int64_t(played.size() / ch);
	int64_t tail_frames = int64_t(ref.tail.size() / ch);
	int64_t head_frames = int64_t(ref.head.size() / ch);
	constexpr int64_t probe = 1024;
	if (played_frames < probe || tail_frames < probe) {
		std::printf("repeat audio                 too little audio recorded to compare\n");
		return;
	}

	// Find where in the reference tail the recording starts. Periodic sound, such as a test tone,
	// matches at every period, so equal matches go to the one nearest the position.
	auto difference = [&](const float* a, const float* b, int64_t frames, double stop) {
		double sum = 0;
		for (size_t i = 0; i < size_t(frames) * ch && sum < stop; i++)
			sum += std::fabs(a[i] - b[i]);
		return sum;
	};
	int64_t expected = std::llround(played_from * ref.format.sample_rate) - ref.tail_start;
	constexpr double tie = 1e-3;
	int64_t best = -1;
	double best_sum = INFINITY;
	for (int64_t f = 0; f + probe <= tail_frames; f++) {
		double sum = difference(played.data(), ref.tail.data() + size_t(f) * ch, probe, best_sum + tie);
		bool better = sum < best_sum - tie;
		bool as_good_and_nearer = sum <= best_sum + tie && std::llabs(f - expected) < std::llabs(best - expected);
		if (better || as_good_and_nearer) {
			best_sum = std::min(sum, best_sum);
			best = f;
		}
	}

	// Up to the loop the recording follows the tail, and after it the head
	int64_t loop = tail_frames - best;
	if (loop >= played_frames) {
		std::printf("repeat audio                 the loop isn't in the recording\n");
		return;
	}
	double end_error = 0;
	for (size_t i = 0; i < size_t(loop) * ch; i++)
		end_error = std::max(end_error, double(std::fabs(played[i] - ref.tail[size_t(best) * ch + i])));
	int64_t compare = std::min(played_frames - loop, head_frames);
	double start_error = 0;
	for (size_t i = 0; i < size_t(compare) * ch; i++)
		start_error = std::max(start_error, double(std::fabs(played[size_t(loop) * ch + i] - ref.head[i])));
	std::printf("repeat audio                 largest difference %.6f before the loop, %.6f after\n", end_error, start_error);
	if (start_error < 1e-6)
		return;

	// Where the file's start best matches what was played after the loop
	int64_t shift_best = 0;
	double shift_sum = INFINITY;
	for (int64_t d = -4096; d <= 4096; d++) {
		if (loop + d < 0 || loop + d + probe > played_frames)
			continue;
		double sum = difference(played.data() + size_t(loop + d) * ch, ref.head.data(), probe, shift_sum);
		if (sum < shift_sum) {
			shift_sum = sum;
			shift_best = d;
		}
	}
	std::printf("  the file's start matches best %lld samples %s the loop point, differing by %.6f on average\n",
		static_cast<long long>(std::llabs(shift_best)), shift_best >= 0 ? "after" : "before", shift_sum / double(probe * int64_t(ch)));
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	return DefWindowProcW(hwnd, msg, wp, lp);
}

}

int wmain(int argc, wchar_t** argv) {
	bool snapshot = argc == 5 && std::wcscmp(argv[2], L"--snapshot") == 0;
	bool view = argc == 5 && std::wcscmp(argv[2], L"--view") == 0;
	bool memory = argc == 3 && std::wcscmp(argv[2], L"--memory") == 0;
	bool plugin = argc == 4 && std::wcscmp(argv[2], L"--plugin") == 0;
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 2 && !snapshot && !view && !memory && !plugin) {
		std::fprintf(stderr, "usage: tegu_seek_bench <file> [--plugin <folder> | --snapshot <seconds> <png> | --view <png> <ico> | --memory]\n");
		return 2;
	}
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = window_proc;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"tegu_seek_bench";
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"tegu_seek_bench", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 960, 540, nullptr, nullptr, wc.hInstance, nullptr);

	// Audio goes to memory in the file's own format, never to a device, and the reference decode
	// is what a loop must play
	reference_audio reference = decode_reference_audio(argv[1], 2, 3);
	audio_output::format capture_format = reference.format.channels > 0 ? reference.format : audio_output::format{48000, 2, 3};
	auto capture = std::make_unique<capture_output>(capture_format);
	capture_output* audio = capture.get();
	player p(hwnd, hwnd, std::move(capture));
	std::string handler = ffmpeg_id;
	if (plugin) {
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		p.set_plugins(find_plugins(argv[3]), executable);
		handler = "ffmpeg";
	}

	// Opening the file a second time shows whether closing gave back what opening took
	if (memory) {
		wait_until([] { return false; }, 1);
		print_memory("no file open");
		for (const char* pass : {"first", "second"}) {
			p.open(argv[1], 0, handler);
			wait_until([&] { return p.has_media(); }, 10);
			wait_until([] { return false; }, 2);
			print_memory((std::string(pass) + " open, playing").c_str());
			p.close();
			wait_until([] { return false; }, 2);
			print_memory((std::string(pass) + " open, closed").c_str());
		}
		return 0;
	}

	// Opening. The first open also waits for the renderer's device, which a running player
	// already has when the user opens a file.
	for (const char* name : {"first open", "second open"}) {
		p.open(argv[1], 0, handler);
		double opened = wait_until([&] { return p.has_media() || p.title().starts_with(L"Can't open"); }, 10);
		if (!p.has_media()) {
			std::fwprintf(stderr, L"%ls\n", p.title().c_str());
			return 1;
		}
		double playing = wait_until([&] {
			double pos = p.position();
			return !std::isnan(pos) && pos > 0;
		}, 10);
		std::printf("%-12s to ready         %6.1f ms\n%-12s to playing       %6.1f ms\n", name, opened * 1000, name, (opened + playing) * 1000);
		if (snapshot || view)
			break;
	}

	if (view) {
		// The app takes its picture from its icon resource, and this program from the icon file
		if (auto icon = static_cast<HICON>(LoadImageW(nullptr, argv[4], IMAGE_ICON, 256, 256, LR_LOADFROMFILE))) {
			p.set_audio_picture(icon_pixels(icon));
			DestroyIcon(icon);
		}
		wait_until([] { return false; }, 0.5);
		if (!p.save_view(argv[3])) {
			std::fprintf(stderr, "can't save the view\n");
			return 1;
		}
		std::printf("saved the view\n");
		return 0;
	}
	p.set_paused(true);

	// The clocks start just before the first frame is up, and paused seeks compare against the
	// frame on screen. Files without video never show one, so they skip the frame checks.
	bool video = !std::isnan(wait_until([&] { return !std::isnan(p.frame_time()); }, 1));

	if (snapshot) {
		double target = std::wcstod(argv[3], nullptr);
		double before = p.frame_time();
		double took = paused_seek(p, target, seek_mode::exact);
		if (std::isnan(took)) {
			std::fprintf(stderr, "the seek to %.3f showed no new frame, still at %.3f\n", target, before);
			return 1;
		}
		if (!p.save_frame(argv[4])) {
			std::fprintf(stderr, "no frame to save\n");
			return 1;
		}
		std::printf("saved the frame at %.3f s, shown %.1f ms after the seek\n", p.frame_time(), took * 1000);
		return 0;
	}

	double duration = p.duration();
	if (std::isnan(duration) || duration < 3) {
		std::fprintf(stderr, "needs a file of known duration, at least 3 seconds long\n");
		return 1;
	}
	std::mt19937 rng(1);
	std::uniform_real_distribution<double> random_time(0, duration - 2);

	// Paused seeks, checked against the frame expected at the target
	auto paused_seeks = [&](seek_mode mode, const char* name, double max_before, double max_after) {
		timings t;
		int wrong = 0;
		int unchanged = 0;
		for (int i = 0; i < 40; i++) {
			double target = random_time(rng);
			double took = paused_seek(p, target, mode);
			double shown = p.frame_time();
			bool expected = target - shown <= max_before && shown - target <= max_after;
			if (std::isnan(took) && expected) {
				// The frame for this target was already on screen, so nothing changed to time
				unchanged++;
				continue;
			}
			t.add(took);
			if (!expected) {
				wrong++;
				std::printf("  %s to %.3f showed the frame at %.3f\n", name, target, shown);
			}
		}
		t.print(name);
		if (unchanged)
			std::printf("  %d of 40 targets were on the frame already shown\n", unchanged);
		if (wrong)
			std::printf("  %d of 40 showed a frame outside the expected range\n", wrong);
	};
	// An exact seek shows the frame covering the target, or the next one within 1 ms of it. A fast
	// seek shows a frame at most 1 s before the target, plus the length of a frame.
	if (video) {
		paused_seeks(seek_mode::exact, "exact seek, paused", 0.1, 0.001);
		paused_seeks(seek_mode::fast, "fast seek, paused", 1.1, 0.001);
	} else {
		std::printf("no video, so no paused seeks or scrubbing\n");
	}

	// Scrubbing sends a fast seek every 16 ms for 2 s, as a mouse drag does
	if (video) {
		int frames = 0;
		double last = p.frame_time();
		double start = clock_time();
		for (int i = 0; i < 125; i++) {
			p.seek((duration - 1) * i / 125.0, seek_mode::fast);
			wait_until([&] { return clock_time() - start >= (i + 1) * 0.016; }, 1);
			double shown = p.frame_time();
			if (shown != last) {
				frames++;
				last = shown;
			}
		}
		double settle = paused_seek(p, duration / 3 + 0.0123, seek_mode::exact);
		std::printf("scrub for 2 s                %d frames shown, then exact seek in %.1f ms\n", frames, settle * 1000);
	}

	// Frame steps. Stepping forward records the frames on the way, and stepping back must land on
	// them again, one press at a time and with three quick presses in a row.
	if (video) {
		paused_seek(p, duration / 2 + 0.0123, seek_mode::exact);
		std::vector<double> frames = {p.frame_time()};
		auto wait_for_new_frame = [&](double before) {
			return wait_until([&] { return p.frame_time() != before; }, 2);
		};
		for (int i = 0; i < 6; i++) {
			p.step_frame();
			wait_for_new_frame(frames.back());
			frames.push_back(p.frame_time());
		}

		timings back;
		int wrong = 0;
		for (int i = 0; i < 3; i++) {
			double before = p.frame_time();
			p.step_back_frame();
			back.add(wait_for_new_frame(before));
			if (p.frame_time() != frames[frames.size() - 2 - i])
				wrong++;
		}
		double before = p.frame_time();
		for (int i = 0; i < 3; i++)
			p.step_back_frame();
		wait_for_new_frame(before);
		wait_until([&] { return p.frame_time() == frames[0]; }, 2);
		bool quick_ok = p.frame_time() == frames[0];

		back.print("step back a frame");
		std::printf("  stepped forward through %.3f to %.3f s, back %s, three quick presses %s\n", frames.front(), frames.back(), wrong ? "missed" : "matched", quick_ok ? "matched" : "missed");
	}

	// Resuming after a seek made while paused must not hold the video for the time spent paused
	// before the seek
	if (video) {
		p.set_paused(false);
		wait_until([] { return false; }, 0.5);
		p.set_paused(true);
		wait_until([] { return false; }, 1.5);
		paused_seek(p, duration / 4 + 0.0123, seek_mode::exact);
		wait_until([] { return false; }, 0.3);
		double before = p.frame_time();
		p.set_paused(false);
		double moved = wait_until([&] { return p.frame_time() != before; }, 5);
		std::printf("resume after paused seek     next frame after %.1f ms\n", moved * 1000);
		p.set_paused(true);
	}

	// A playing seek is done when the position passes the target. The position follows the audio
	// once it plays, and the video until then.
	{
		p.set_paused(false);
		timings t;
		for (int i = 0; i < 20; i++) {
			double target = random_time(rng);
			p.seek(target, seek_mode::exact);
			t.add(wait_until([&] {
				double pos = p.position();
				return !std::isnan(pos) && pos > target + 0.001 && pos < target + 1;
			}, 5));
			wait_until([] { return false; }, 0.3);
		}
		t.print("exact seek, playing");
	}

	// With repeat on, playing into the end starts over without a gap. Across the loop point, the
	// position must keep up with real time and no frame may stay up much longer than its share.
	{
		// Measuring starts once playback has settled after the seek
		p.set_repeat(true);
		p.seek(duration - 1.5, seek_mode::exact);
		wait_until([&] {
			double pos = p.position();
			return !std::isnan(pos) && pos > duration - 1.5;
		}, 5);
		wait_until([] { return false; }, 0.4);
		audio->start_recording();
		double recording_from = p.position();

		double start = clock_time();
		double last_pos = p.position();
		double last_time = start;
		double unwrap = 0;
		double first_pos = last_pos;
		double stall = 0;
		bool wrapped = false;
		double last_frame = p.frame_time();
		double last_frame_change = start;
		double longest_frame = 0;
		wait_until([&] {
			double now = clock_time();
			double pos = p.position();
			if (std::isnan(pos))
				return false;
			// The file's own end can differ from its container duration, so the wrap is unwrapped
			// by continuity. A gap still shows as the position standing still on either side.
			if (pos < last_pos - duration / 2) {
				unwrap += last_pos + (now - last_time) - pos;
				wrapped = true;
			}
			last_pos = pos;
			last_time = now;
			// How far the position fell behind the time played since the start
			stall = std::max(stall, (now - start) - (pos + unwrap - first_pos));
			double frame = p.frame_time();
			if (frame != last_frame) {
				longest_frame = std::max(longest_frame, now - last_frame_change);
				last_frame = frame;
				last_frame_change = now;
			}
			return wrapped && pos > 0.5;
		}, 5);

		if (!wrapped)
			std::printf("repeat                       did not start over, at %.3f s, %s\n", p.position(), p.paused() ? "paused" : "playing");
		else if (video)
			std::printf("repeat                       position behind real time by at most %.1f ms, longest frame %.1f ms\n", stall * 1000, longest_frame * 1000);
		else
			std::printf("repeat                       position behind real time by at most %.1f ms\n", stall * 1000);
		std::vector<float> played = audio->stop_recording();
		if (wrapped && reference.format.channels > 0)
			check_loop_audio(played, reference, recording_from);

		// Seeking after a loop lands in the file as before
		if (video && wrapped) {
			p.set_paused(true);
			double target = duration / 3 + 0.0123;
			paused_seek(p, target, seek_mode::exact);
			double shown = p.frame_time();
			std::printf("  exact seek after the loop to %.3f showed the frame at %.3f\n", target, shown);
		}
		p.set_repeat(false);
	}
	return 0;
}
