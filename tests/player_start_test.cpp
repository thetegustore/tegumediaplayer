// Opening a file at a start position plays from there. The audio goes to memory and the window
// stays hidden.
//
//   player_start_test <media file at least 2 seconds long>

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"

#include <windows.h>
#include <objbase.h>

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <memory>

using namespace tegu;

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: player_start_test <media file at least 2 seconds long>\n");
		return 2;
	}
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"player_start_test";
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 320, 180, nullptr, nullptr, wc.hInstance, nullptr);

	{
		player p(hwnd, hwnd, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		test::use_ffmpeg_plugin(p);
		p.open(argv[1], 1.5, test::ffmpeg_plugin_id);
		for (int i = 0; i < 300 && !p.has_media(); i++)
			Sleep(10);

		// Paused once it is open, which pausing before the open doesn't do, so the position is read at
		// rest
		p.set_paused(true);
		double position = p.position();
		for (int i = 0; i < 100; i++) {
			Sleep(10);
			double now = p.position();
			if (now == position)
				break;
			position = now;
		}
		CHECK(p.paused());
		CHECK(position >= 1.5 && position < 1.6);
		if (!(position >= 1.5 && position < 1.6))
			std::fprintf(stderr, "  the position is %g\n", position);
	}

	DestroyWindow(hwnd);
	CoUninitialize();
	std::printf("%s opening_at_a_position_starts_there\n", test::failed ? "FAIL" : "ok  ");
	return test::failed ? 1 : 0;
}
