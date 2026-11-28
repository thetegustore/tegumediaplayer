// Closing a file while it is still opening must leave nothing behind that uses it, such as an
// audio source pointing into the closed file's state. A read of freed memory seldom crashes, so
// this test catches it when built with AddressSanitizer, through the asan preset.
//
//   player_close_test <media file with audio>

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"

#include <windows.h>
#include <objbase.h>
#include <timeapi.h>

#include <cstdio>
#include <cwchar>
#include <memory>
#include <random>

using namespace tegu;

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: player_close_test <media file with audio>\n");
		return 2;
	}
	timeBeginPeriod(1);
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"player_close_test";
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 320, 180, nullptr, nullptr, wc.hInstance, nullptr);

	{
		// The capture output keeps asking for samples between the closes, as a device would
		player p(hwnd, hwnd, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		test::use_ffmpeg_plugin(p);
		std::mt19937 rng(7);
		std::uniform_int_distribution<int> open_for(0, 30);
		std::uniform_int_distribution<int> closed_for(0, 3);
		for (int i = 0; i < 300; i++) {
			p.open(argv[1], 0, test::ffmpeg_plugin_id);
			Sleep(DWORD(open_for(rng)));
			p.close();
			CHECK(!p.has_media());
			Sleep(DWORD(closed_for(rng)));
		}
	}

	DestroyWindow(hwnd);
	CoUninitialize();
	std::printf("%s closing_while_opening_leaves_nothing_behind\n", test::failed ? "FAIL" : "ok  ");
	return test::failed ? 1 : 0;
}
