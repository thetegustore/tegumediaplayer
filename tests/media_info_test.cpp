// What the description of a file says about its container, tags, cover art and streams, as the
// FFmpeg plugin describes it in a process of its own, which is this program run with
// plugin_host_argument
//
//   media_info_test <tests/media/short.mkv> <tests/media/tagged.m4a> <tests/media/tagged.opus>

#include "player/media_describer.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <objbase.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <optional>
#include <string_view>

using namespace tegu;

namespace {

std::optional<std::wstring> value(const std::vector<info_field>& fields, std::wstring_view name) {
	auto it = std::find_if(fields.begin(), fields.end(), [&](const info_field& f) { return f.name == name; });
	return it == fields.end() ? std::nullopt : std::optional(it->value);
}

std::optional<media_info> describe_file(const wchar_t* path) {
	constexpr UINT described = WM_APP + 1;
	HWND window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	std::optional<media_info> info;
	{
		media_describer describer(window, described, test::executable_path());
		describer.set_plugins(test::ffmpeg_plugin());
		describer.request(path);
		for (int i = 0; i < 1000 && !info; i++) {
			MSG msg;
			if (!PeekMessageW(&msg, window, described, described, PM_REMOVE)) {
				Sleep(10);
				continue;
			}
			for (const media_describer::description& d : describer.take()) {
				if (d.info)
					info = *d.info;
			}
		}
	}
	DestroyWindow(window);
	return info;
}

// tagged.m4a has tags and cover art, made with:
//   ffmpeg -f lavfi -i sine=frequency=440:d=0.5 -f lavfi -i testsrc2=size=96x64:rate=1:duration=1
//     -map 0:a -map 1:v -frames:v 1 -c:a aac -b:a 32k -c:v png -disposition:v attached_pic
//     -metadata title="A Title" -metadata artist="An Artist" -metadata album="An Album"
//     -metadata date=2024 -metadata genre=Test -metadata track=3/12
//     -metadata comment="<two lines>" tagged.m4a
void tags_and_cover_art(const wchar_t* path) {
	std::optional<media_info> info = describe_file(path);
	CHECK(info.has_value());
	if (!info)
		return;
	CHECK(value(info->tags, L"Title") == L"A Title");
	CHECK(tagged_title(*info) == format_ui_string(str::media_info::artist_title, std::wstring(L"An Artist"), std::wstring(L"A Title")));
	CHECK(value(info->tags, L"Track") == L"3/12");
	CHECK(value(info->tags, L"Major brand").has_value());
	CHECK(info->cover.width == 96 && info->cover.height == 64);
	CHECK(info->cover.pixels.size() == 96 * 64);
	CHECK(info->streams.size() == 2 && info->streams[1].kind == ui_string(str::media_info::cover_art_kind));
}

// tagged.opus keeps its tags in its audio stream, as Ogg files do, made with:
//   ffmpeg -f lavfi -i sine=frequency=440:d=0.5 -c:a libopus -b:a 16k
//     -metadata title="A Title" -metadata artist="An Artist" tagged.opus
void tags_of_the_audio_stream_stand_for_the_files(const wchar_t* path) {
	std::optional<media_info> info = describe_file(path);
	CHECK(info.has_value());
	if (!info)
		return;
	CHECK(tagged_title(*info) == format_ui_string(str::media_info::artist_title, std::wstring(L"An Artist"), std::wstring(L"A Title")));
	CHECK(info->streams.size() == 1 && !value(info->streams[0].fields, L"Title"));
}

// A title without an artist stands alone, and without a title there is none
void titles_without_an_artist_or_a_title() {
	media_info info;
	CHECK(tagged_title(info).empty());
	info.tags = {{L"Artist", L"An Artist"}};
	CHECK(tagged_title(info).empty());
	info.tags = {{L"title", L"A Title"}};
	CHECK(tagged_title(info) == L"A Title");
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 4) {
		std::fprintf(stderr, "usage: media_info_test <tests/media/short.mkv> <tests/media/tagged.m4a> <tests/media/tagged.opus>\n");
		return 2;
	}

	tags_and_cover_art(argv[2]);
	std::printf("%s describes_tags_and_cover_art\n", test::failed ? "FAIL" : "ok  ");
	bool failed_before = test::failed;
	test::failed = false;

	tags_of_the_audio_stream_stand_for_the_files(argv[3]);
	std::printf("%s tags_of_the_audio_stream_stand_for_the_files\n", test::failed ? "FAIL" : "ok  ");
	failed_before = failed_before || test::failed;
	test::failed = false;

	titles_without_an_artist_or_a_title();
	std::printf("%s titles_without_an_artist_or_a_title\n", test::failed ? "FAIL" : "ok  ");
	failed_before = failed_before || test::failed;
	test::failed = false;

	std::optional<media_info> described = describe_file(argv[1]);
	if (!described) {
		std::fprintf(stderr, "can't open the file\n");
		return 1;
	}
	const media_info& info = *described;

	// The file and its container
	CHECK(info.path == argv[1]);
	CHECK(info.cover.empty());
	namespace s = str::media_info;
	CHECK(value(info.file, ui_string(s::format)).value_or(L"").starts_with(L"Matroska"));
	CHECK(value(info.file, ui_string(s::length)) == L"0:02");
	CHECK(value(info.file, ui_string(s::size)).has_value());
	CHECK(value(info.tags, L"Encoder").value_or(L"").starts_with(L"Lavf"));
	CHECK(info.chapters.empty());

	// Each stream in file order
	CHECK(info.streams.size() == 2);
	if (info.streams.size() == 2) {
		const stream_info& video = info.streams[0];
		CHECK(video.index == 0 && video.kind == ui_string(s::video_kind));
		CHECK(value(video.fields, ui_string(s::codec)).value_or(L"").ends_with(L"(h264)"));
		CHECK(value(video.fields, ui_string(s::profile)) == L"High");
		CHECK(value(video.fields, ui_string(s::size)) == L"160 \U000000D7 90");
		CHECK(value(video.fields, ui_string(s::display_aspect_ratio)) == L"16:9");
		CHECK(!value(video.fields, ui_string(s::pixel_aspect_ratio)));
		CHECK(value(video.fields, ui_string(s::frame_rate)) == format_ui_string(s::frames_per_second, std::wstring(L"25")));
		CHECK(value(video.fields, ui_string(s::pixel_format)) == format_ui_string(s::pixel_format_bits, std::wstring(L"yuv420p"), 8));
		CHECK(value(video.fields, ui_string(s::color_range)) == ui_string(s::limited_range));
		CHECK(value(video.fields, ui_string(s::scan)) == ui_string(s::progressive));
		CHECK(value(video.fields, L"Duration") == L"00:00:02.000000000"); // a tag of the stream

		const stream_info& audio = info.streams[1];
		CHECK(audio.index == 1 && audio.kind == ui_string(s::audio_kind));
		CHECK(value(audio.fields, ui_string(s::codec)).value_or(L"").ends_with(L"(aac)"));
		CHECK(value(audio.fields, ui_string(s::profile)) == L"LC");
		CHECK(value(audio.fields, ui_string(s::sample_rate)) == format_ui_string(s::hertz, 48000));
		CHECK(value(audio.fields, ui_string(s::channels)) == L"1 (mono)");
		CHECK(value(audio.fields, ui_string(s::sample_format)) == L"fltp");
	}

	std::printf("%s describes_the_container_tags_and_streams\n", test::failed ? "FAIL" : "ok  ");
	return test::failed || failed_before ? 1 : 0;
}
