// Reading and writing XSPF playlists: track locations as URIs, titles and lengths in milliseconds

#include "playlist/formats/formats.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <string>
#include <string_view>

using namespace tegu;

namespace {

const std::filesystem::path folder = L"C:\\lists";

std::optional<std::vector<playlist_item>> read(std::string_view text) {
	return xspf_format.read({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, folder);
}

void tracks_give_location_title_and_length() {
	auto items = read(R"(<?xml version="1.0" encoding="UTF-8"?>
<playlist version="1" xmlns="http://xspf.org/ns/0/">
	<trackList>
		<track><location>file:///C:/My%20Music/a.mp3</location><title>Song</title><duration>61500</duration></track>
		<track><location>sub%20dir/b.mp3</location></track>
		<track><location>http://example.com/live</location><creator>x</creator></track>
		<track><title>No location</title></track>
	</trackList>
</playlist>)");
	CHECK(items && items->size() == 3);
	CHECK((*items)[0].location == L"C:\\My Music\\a.mp3");
	CHECK((*items)[0].title == L"Song" && (*items)[0].duration == 61.5);
	CHECK((*items)[1].location == L"C:\\lists\\sub dir\\b.mp3" && !(*items)[1].duration);
	CHECK((*items)[2].location == L"http://example.com/live");
}

void a_namespace_prefix_reads_too() {
	auto items = read(R"(<x:playlist version="1" xmlns:x="http://xspf.org/ns/0/"><x:trackList><x:track><x:location>a.mp3</x:location></x:track></x:trackList></x:playlist>)");
	CHECK(items && items->size() == 1 && (*items)[0].location == L"C:\\lists\\a.mp3");
}

void other_xml_and_broken_xml_are_no_playlists() {
	CHECK(!read("<html><body/></html>"));
	CHECK(!read("<playlist><trackList><track>"));
	CHECK(!read(""));
}

void an_empty_track_list_is_an_empty_playlist() {
	auto items = read(R"(<playlist version="1" xmlns="http://xspf.org/ns/0/"><trackList/></playlist>)");
	CHECK(items && items->empty());
}

void what_is_written_reads_back() {
	std::vector<playlist_item> items = {
		{L"C:\\lists\\sub\\a #1 & b.mp3", L"<Song>", 61.5},
		{L"\\\\nas\\media\\\U00003042.flac"},
		{L"http://example.com/live?a=1&b=2", L"Live"},
	};
	std::string text = xspf_format.write(items, folder);
	CHECK(text.find("<location>sub/a%20%231%20%26%20b.mp3</location>") != std::string::npos);
	CHECK(text.find("<duration>61500</duration>") != std::string::npos);
	auto back = read(text);
	CHECK(back && *back == items);
}

}

int main() {
	const test::test_case tests[] = {
		{"tracks_give_location_title_and_length", tracks_give_location_title_and_length},
		{"a_namespace_prefix_reads_too", a_namespace_prefix_reads_too},
		{"other_xml_and_broken_xml_are_no_playlists", other_xml_and_broken_xml_are_no_playlists},
		{"an_empty_track_list_is_an_empty_playlist", an_empty_track_list_is_an_empty_playlist},
		{"what_is_written_reads_back", what_is_written_reads_back},
	};
	return test::run_tests(tests);
}
