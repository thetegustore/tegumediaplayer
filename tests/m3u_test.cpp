// Reading and writing M3U and M3U8 playlists: locations, #EXTINF lines, text encodings, and HLS
// streams, which aren't playlists of files

#include "playlist/formats/formats.hpp"
#include "util/utf8.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <windows.h>

#include <string>
#include <string_view>

using namespace tegu;

namespace {

const std::filesystem::path folder = L"C:\\lists";

std::optional<std::vector<playlist_item>> read(const playlist_format& format, std::string_view text) {
	return format.read({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, folder);
}

void locations_resolve_against_the_folder() {
	auto items = read(m3u8_format, "a.mp3\r\nsub/b.mp3\n\n  C:\\music\\c.mp3  \n\\\\nas\\d.mp3\n../e.mp3\n");
	CHECK(items && items->size() == 5);
	CHECK((*items)[0].location == L"C:\\lists\\a.mp3");
	CHECK((*items)[1].location == L"C:\\lists\\sub\\b.mp3");
	CHECK((*items)[2].location == L"C:\\music\\c.mp3");
	CHECK((*items)[3].location == L"\\\\nas\\d.mp3");
	CHECK((*items)[4].location == L"C:\\e.mp3");
}

void urls_stay_and_file_uris_become_paths() {
	auto items = read(m3u8_format, "http://example.com/live?x=1\nfile:///D:/My%20Music/a.mp3\n");
	CHECK(items && items->size() == 2);
	CHECK((*items)[0].location == L"http://example.com/live?x=1");
	CHECK((*items)[1].location == L"D:\\My Music\\a.mp3");
}

void extinf_gives_the_next_location_its_length_and_title() {
	auto items = read(m3u8_format, "#EXTM3U\n#EXTINF:123,Artist - Song\na.mp3\n#EXTINF:-1 tvg-name=\"x, y\",Live\nhttp://x/live\nb.mp3\n# a comment\n");
	CHECK(items && items->size() == 3);
	CHECK((*items)[0].title == L"Artist - Song" && (*items)[0].duration == 123.0);
	CHECK((*items)[1].title == L"Live" && !(*items)[1].duration);
	CHECK((*items)[2].title.empty() && !(*items)[2].duration);
}

void hls_streams_are_no_playlists() {
	CHECK(!read(m3u8_format, "#EXTM3U\n#EXT-X-TARGETDURATION:10\n#EXTINF:9.0,\nseg0.ts\n"));
	CHECK(!read(m3u8_format, "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1280000\nlow/index.m3u8\n"));
	CHECK(!read(m3u_format, "#EXTM3U\n#EXT-X-TARGETDURATION:10\nseg0.ts\n"));
}

void m3u8_is_utf8_with_or_without_a_bom() {
	for (std::string_view text : {"\xEF\xBB\xBF\xC3\xA9.mp3\n", "\xC3\xA9.mp3\n"}) {
		auto items = read(m3u8_format, text);
		CHECK(items && items->size() == 1 && (*items)[0].location == L"C:\\lists\\\U000000E9.mp3");
	}
}

// Text that isn't valid UTF-8 is in the system's code page
void m3u_tells_utf8_from_the_code_page() {
	auto utf8 = read(m3u_format, "\xC3\xA9.mp3\n");
	CHECK(utf8 && (*utf8)[0].location == L"C:\\lists\\\U000000E9.mp3");
	auto ansi = read(m3u_format, "\xE9.mp3\n");
	CHECK(ansi && (*ansi)[0].location == L"C:\\lists\\" + from_code_page("\xE9", CP_ACP) + L".mp3");
}

void writing_gives_extinf_and_relative_paths() {
	std::vector<playlist_item> items = {
		{L"C:\\lists\\sub\\a.mp3", L"Song", 61.4},
		{L"C:\\music\\b.mp3"},
		{L"http://x/live", L"Live"},
		{L"C:\\lists\\\U000000E9.mp3", L"", 10.0},
	};
	std::string text = m3u8_format.write(items, folder);
	CHECK(text == "#EXTM3U\n#EXTINF:61,Song\nsub\\a.mp3\nC:\\music\\b.mp3\n#EXTINF:-1,Live\nhttp://x/live\n#EXTINF:10,\n\xC3\xA9.mp3\n");
}

void what_is_written_reads_back() {
	std::vector<playlist_item> items = {{L"C:\\lists\\a b.mp3", L"A", 30.0}, {L"D:\\x\\\U00003042.flac"}, {L"http://x/live"}};
	auto back = read(m3u_format, m3u_format.write(items, folder));
	CHECK(back && *back == items);
}

}

int main() {
	const test::test_case tests[] = {
		{"locations_resolve_against_the_folder", locations_resolve_against_the_folder},
		{"urls_stay_and_file_uris_become_paths", urls_stay_and_file_uris_become_paths},
		{"extinf_gives_the_next_location_its_length_and_title", extinf_gives_the_next_location_its_length_and_title},
		{"hls_streams_are_no_playlists", hls_streams_are_no_playlists},
		{"m3u8_is_utf8_with_or_without_a_bom", m3u8_is_utf8_with_or_without_a_bom},
		{"m3u_tells_utf8_from_the_code_page", m3u_tells_utf8_from_the_code_page},
		{"writing_gives_extinf_and_relative_paths", writing_gives_extinf_and_relative_paths},
		{"what_is_written_reads_back", what_is_written_reads_back},
	};
	return test::run_tests(tests);
}
