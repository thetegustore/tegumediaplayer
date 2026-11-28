// Audio that decodes into frames of a few dozen samples, such as ADX, plays without gaps. The
// audio goes to memory, through a buffer as long as a device's, and the window stays hidden.
//
//   player_small_frames_test <ADX file of a tone, at least 1.5 seconds long>

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/played_audio.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/wait.hpp"

#include <windows.h>
#include <objbase.h>

#include <cwchar>
#include <memory>
#include <string>

using namespace tegu;

namespace {

std::wstring media;

// As long as a shared WASAPI output's
constexpr double output_buffer = 0.04;

void it_plays_without_gaps() {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		auto output = std::make_unique<capture_output>(audio_output::format{44100, 2, 3}, output_buffer);
		capture_output& played = *output;
		player p(window, window, std::move(output));
		test::use_ffmpeg_plugin(p);
		p.open(media, 0, test::ffmpeg_plugin_id);
		CHECK(test::wait_until([&] { return p.has_media(); }));
		CHECK(test::play_for(played, 1.2));
		playback_statistics stats = p.statistics();
		CHECK(stats.audio_decoded > 0);
		CHECK(stats.audio_gaps == 0);
	}
	DestroyWindow(window);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc < 2 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	media = argv[1];
	const test::test_case tests[] = {
		{"it_plays_without_gaps", it_plays_without_gaps},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
