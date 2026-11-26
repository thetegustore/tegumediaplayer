// Draws the control bar in several states, in the light and the dark mode, into one PNG file, from a
// hidden window, to look at its
// drawing without opening anything on screen.
//
//   tegu_bar_snapshot <png> [zoom]

#include "app/control_bar.hpp"
#include "util/png_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <vector>

using namespace tegu;

int wmain(int argc, wchar_t** argv) {
	if (argc < 2) {
		std::fprintf(stderr, "usage: tegu_bar_snapshot <png> [zoom]\n");
		return 2;
	}
	int zoom = argc >= 3 ? std::max(1, _wtoi(argv[2])) : 3;
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	constexpr int width = 640;
	HWND parent = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, width, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	control_bar bar;
	bar.create(GetModuleHandleW(nullptr), parent, {});
	int height = bar.height();
	SetWindowPos(bar.hwnd(), nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE);

	// One row per state
	std::vector<control_bar::state> states;
	control_bar::state playing;
	playing.has_media = true;
	playing.paused = false;
	playing.position = 754;
	playing.duration = 3725;
	states.push_back(playing);
	control_bar::state quiet = playing;
	quiet.volume = 0.3f;
	quiet.repeat = repeat_mode::file;
	quiet.shuffle = true;
	quiet.has_items = true;
	quiet.has_next = true;
	quiet.remaining_time = true;
	states.push_back(quiet);
	control_bar::state silent = playing;
	silent.volume = 0;
	silent.paused = true;
	states.push_back(silent);
	control_bar::state muted = playing;
	muted.muted = true;
	muted.fullscreen = true;
	states.push_back(muted);
	for (float volume : {1.5f, 2.7f, 5.25f}) {
		control_bar::state boosted = playing;
		boosted.volume = volume;
		states.push_back(boosted);
	}
	control_bar::state muted_boost = playing;
	muted_boost.volume = 2.4f;
	muted_boost.muted = true;
	states.push_back(muted_boost);
	for (double speed : {1.5, 8.0}) {
		control_bar::state fast = playing;
		fast.speed = speed;
		states.push_back(fast);
	}
	states.push_back(control_bar::state{});

	// Each state in the light mode, then each again in the dark mode
	size_t light_rows = states.size();
	for (size_t i = 0; i < light_rows; i++)
		states.push_back(states[i]);

	// Draw each row into a top-down 32-bit bitmap
	int rows = int(states.size());
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = width;
	info.bmiHeader.biHeight = -height * rows;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	void* bits = nullptr;
	HDC dc = CreateCompatibleDC(nullptr);
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	SelectObject(dc, bitmap);
	for (int i = 0; i < rows; i++) {
		if (size_t(i) == light_rows)
			bar.set_dark(true);
		bar.set_state(states[size_t(i)]);
		SetViewportOrgEx(dc, 0, i * height, nullptr);
		SendMessageW(bar.hwnd(), WM_PRINT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT | PRF_CHILDREN | PRF_NONCLIENT);
	}
	SetViewportOrgEx(dc, 0, 0, nullptr);
	GdiFlush();

	// Enlarge with whole pixels so single pixels stay visible
	int out_width = width * zoom;
	int out_height = height * rows * zoom;
	std::vector<uint32_t> out(size_t(out_width) * size_t(out_height));
	const auto* src = static_cast<const uint32_t*>(bits);
	for (int y = 0; y < out_height; y++) {
		for (int x = 0; x < out_width; x++)
			out[size_t(y) * size_t(out_width) + size_t(x)] = src[size_t(y / zoom) * size_t(width) + size_t(x / zoom)] | 0xff000000u;
	}
	bool written = write_png(argv[1], reinterpret_cast<const uint8_t*>(out.data()), uint32_t(out_width), uint32_t(out_height), uint32_t(out_width) * 4);

	DeleteDC(dc);
	DeleteObject(bitmap);
	DestroyWindow(parent);
	CoUninitialize();
	if (!written) {
		std::fprintf(stderr, "can't write the file\n");
		return 1;
	}
	return 0;
}
