// The distribution as the dist preset installs it: no FFmpeg DLL is next to tegumediaplayer.exe, and
// the installed player, run as the FFmpeg plugin's process, decodes a file with the DLLs in the
// plugin's folder. Without a distribution the test is skipped.
//
//   dist_test <dist folder> <media file>

#include "export/plugin_pcm_source.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_catalog.hpp"
#include "support/check.hpp"
#include "support/run.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <string_view>

using namespace tegu;

namespace {

constexpr int skipped = 77;

std::filesystem::path dist_folder;
std::filesystem::path media_file;

void no_ffmpeg_dll_is_next_to_the_player() {
	constexpr std::wstring_view ffmpeg_libraries[] = {L"avcodec", L"avdevice", L"avfilter", L"avformat", L"avutil", L"swresample", L"swscale"};
	for (const auto& entry : std::filesystem::directory_iterator(dist_folder)) {
		std::wstring name = entry.path().filename().wstring();
		for (std::wstring_view library : ffmpeg_libraries) {
			bool ffmpeg = name.starts_with(library) && entry.path().extension() == L".dll";
			CHECK(!ffmpeg);
			if (ffmpeg)
				std::fprintf(stderr, "  %ls is next to the player\n", name.c_str());
		}
	}
}

void the_installed_player_decodes_with_the_ffmpeg_plugin() {
	std::vector<plugin_description> plugins = find_plugins(dist_folder / L"plugins");
	const plugin_description* ffmpeg = nullptr;
	for (const plugin_description& plugin : plugins) {
		if (plugin_id(plugin) == "ffmpeg")
			ffmpeg = &plugin;
	}
	CHECK(ffmpeg != nullptr);
	if (!ffmpeg)
		return;
	std::string error;
	std::unique_ptr<plugin_pcm_source> source = plugin_pcm_source::open(dist_folder / L"tegumediaplayer.exe", *ffmpeg, {}, media_file.wstring(), 0, -1, error);
	CHECK(source != nullptr);
	if (!source) {
		std::fprintf(stderr, "  %s\n", error.c_str());
		return;
	}
	std::vector<float> chunk(4096 * size_t(source->pcm_format().channels));
	size_t frames = 0;
	for (size_t read = 1; read > 0;) {
		CHECK(source->read(chunk.data(), 4096, read));
		frames += read;
	}
	CHECK(frames > 0);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc != 3) {
		std::fprintf(stderr, "usage: dist_test <dist folder> <media file>\n");
		return 2;
	}
	dist_folder = argv[1];
	media_file = argv[2];
	if (!std::filesystem::exists(dist_folder / L"tegumediaplayer.exe")) {
		std::printf("no distribution in %ls\n", dist_folder.c_str());
		return skipped;
	}
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"no_ffmpeg_dll_is_next_to_the_player", no_ffmpeg_dll_is_next_to_the_player},
		{"the_installed_player_decodes_with_the_ffmpeg_plugin", the_installed_player_decodes_with_the_ffmpeg_plugin},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
