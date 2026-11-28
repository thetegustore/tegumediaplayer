// The picture the player shows in place of video: while no file is open, again once a file closes,
// and the cover picture of the folder of a file without its own. The audio goes to memory and the
// window stays hidden.
//
//   player_picture_test <media file with video>

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "support/wav_file.hpp"
#include "util/png_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cwchar>
#include <memory>
#include <string>

using namespace tegu;

namespace {

std::wstring media;

constexpr uint32_t red = 0xffff0000;

// A player in a hidden window of 320 by 180, with a red square of 16 by 16 as its picture
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	std::unique_ptr<player> p;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		p = std::make_unique<player>(window, window, std::make_unique<capture_output>(audio_output::format{48000, 2, 3}));
		test::use_ffmpeg_plugin(*p);
		pixel_image picture;
		picture.width = 16;
		picture.height = 16;
		picture.pixels.assign(16 * 16, red);
		p->set_audio_picture(std::move(picture));
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	// Whether the middle of the window turns the color within a few seconds
	bool shows_color(uint32_t color) {
		std::wstring path = (folder.path / L"view.png").wstring();
		for (int i = 0; i < 300; i++) {
			if (p->save_view(path)) {
				pixel_image view = read_png(path.c_str());
				if (view.width == 320 && view.height == 180 && view.pixels[90 * 320 + 160] == color)
					return true;
			}
			Sleep(10);
		}
		return false;
	}

	bool shows_the_picture() { return shows_color(red); }
};

void shows_while_no_file_is_open() {
	fixture f;
	CHECK(f.shows_the_picture());
}

// A file without cover art of its own shows the picture of its folder in place of the player's
void shows_the_cover_picture_beside_a_file_without_one() {
	fixture f;
	std::wstring song = (f.folder.path / L"song.wav").wstring();
	test::write_text(song, test::wav_file(48000, std::vector<int16_t>(48000)));
	constexpr uint32_t blue = 0xff0000ff;
	std::vector<uint32_t> cover(32 * 32, blue);
	CHECK(write_png((f.folder.path / L"cover.png").c_str(), reinterpret_cast<const uint8_t*>(cover.data()), 32, 32, 32 * 4));
	f.p->set_paused(true);
	f.p->open(song, 0, test::ffmpeg_plugin_id);
	CHECK(f.shows_color(blue));
}

void shows_again_once_a_file_closes() {
	fixture f;
	f.p->open(media, 0, test::ffmpeg_plugin_id);
	for (int i = 0; i < 300 && !f.p->has_media(); i++)
		Sleep(10);
	CHECK(f.p->has_media());
	f.p->close();
	CHECK(f.shows_the_picture());
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: player_picture_test <media file with video>\n");
		return 2;
	}
	media = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"shows_while_no_file_is_open", shows_while_no_file_is_open},
		{"shows_again_once_a_file_closes", shows_again_once_a_file_closes},
		{"shows_the_cover_picture_beside_a_file_without_one", shows_the_cover_picture_beside_a_file_without_one},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
