// The SDK's template plugin, as its author built it with the SDK: the player reads its info and plays
// a file with it. The plugin process is this program, run with plugin_host_argument. Audio goes to
// memory and the window stays hidden.
//
//   sdk_template_test <folder holding my_plugin.dll>

#include "audio/capture_output.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;

void the_player_reads_the_template() {
	std::string error;
	std::optional<plugin_description> plugin = read_plugin(plugin_folder / L"my_plugin.dll", error);
	CHECK(plugin.has_value());
	if (!plugin)
		return;
	CHECK(plugin->name == "My plugin");
	CHECK(plugin->extensions == std::vector<std::string>{"tone"});
	CHECK(plugin->settings.settings.size() == 1 && plugin->settings.settings[0].id == "volume");
}

// Two seconds of a tone at the template's volume of 25%
void plays_a_tone_file() {
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	auto output = std::make_unique<capture_output>(audio_output::format{48000, 2, 3});
	capture_output* audio = output.get();
	{
		player p(window, window, std::move(output));
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		p.set_plugins(find_plugins(plugin_folder), executable);

		test::temporary_folder folder;
		std::filesystem::path file = folder.path / L"test.tone";
		test::write_text(file, "TONE 440 2");
		p.open(file.wstring(), 0, "my_plugin");
		for (int i = 0; i < 400 && !p.has_media(); i++)
			Sleep(10);
		CHECK(p.has_media());
		CHECK(p.duration() == 2.0);

		audio->start_recording();
		Sleep(500);
		std::vector<float> samples = audio->stop_recording();
		float loudest = 0;
		for (float s : samples)
			loudest = std::max(loudest, std::abs(s));
		CHECK(std::abs(loudest - 0.25f) < 0.01f);

		for (int i = 0; i < 400 && !p.ended(); i++)
			Sleep(10);
		CHECK(p.ended());
	}
	DestroyWindow(window);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: sdk_template_test <folder holding my_plugin.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"the_player_reads_the_template", the_player_reads_the_template},
		{"plays_a_tone_file", plays_a_tone_file},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
