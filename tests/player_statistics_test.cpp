// Playing a file to its end counts what was read, decoded and shown, and describes the file. The
// audio goes to memory and the window stays hidden.
//
//   player_statistics_test <tests/media/short.mkv>

#include "audio/capture_output.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cwchar>
#include <memory>

using namespace tegu;

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: player_statistics_test <tests/media/short.mkv>\n");
		return 2;
	}
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"player_statistics_test";
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 320, 180, nullptr, nullptr, wc.hInstance, nullptr);

	{
		const audio_output::format device = {48000, 2, 3};
		player p(hwnd, hwnd, std::make_unique<capture_output>(device));
		test::use_ffmpeg_plugin(p);
		CHECK(!p.info());
		CHECK(p.statistics().video_stream == -1 && p.statistics().bytes_read == 0);

		p.open(argv[1], 0, test::ffmpeg_plugin_id);
		for (int i = 0; i < 500 && !p.ended(); i++)
			Sleep(10);
		CHECK(p.ended());

		std::shared_ptr<const media_info> info = p.info();
		CHECK(info && info->streams.size() == 2);

		playback_statistics st = p.statistics();
		CHECK(st.video_stream == 0);
		CHECK(st.audio_stream == 1);
		CHECK(st.output == device);
		CHECK(st.video_format == "yuv420p" || st.video_format == "nv12");
		CHECK(st.bytes_read > 0);
		CHECK(st.video_decoded >= 50); // 2 seconds at 25 frames per second
		CHECK(st.video_shown > 0 && st.video_shown + st.video_skipped <= st.video_decoded);
		CHECK(st.audio_decoded > 0);

		p.close();
		CHECK(!p.info());
		CHECK(p.statistics().video_decoded == 0);
	}

	DestroyWindow(hwnd);
	CoUninitialize();
	std::printf("%s playing_counts_and_describes_the_file\n", test::failed ? "FAIL" : "ok  ");
	return test::failed ? 1 : 0;
}
