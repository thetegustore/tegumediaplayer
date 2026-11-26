// Playlist files on disk: which format an extension picks, reading and writing through it, and
// which locations are written relative to the playlist's folder

#include "player/media_types.hpp"
#include "playlist/playlist_file.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <algorithm>

using namespace tegu;
using test::temporary_folder;
using test::write_text;

namespace {

void the_extension_picks_the_format() {
	CHECK(find_playlist_format(L"a.XSPF") && find_playlist_format(L"a.XSPF")->extension == "xspf");
	CHECK(find_playlist_format(L"a.m3u8")->extension == "m3u8");
	CHECK(find_playlist_format(L"a.m3u")->extension == "m3u");
	CHECK(!find_playlist_format(L"a.mp3"));
	CHECK(!find_playlist_format(L"m3u"));
}

// res/media_types.json lists the playlist types Windows opens with the player
void every_registered_playlist_type_has_a_format() {
	CHECK(playlist_extensions().size() == playlist_formats().size());
	for (std::string_view extension : playlist_extensions())
		CHECK(std::any_of(playlist_formats().begin(), playlist_formats().end(), [&](const playlist_format* f) { return f->extension == extension; }));
}

void a_file_reads_relative_to_its_folder() {
	temporary_folder folder;
	write_text(folder.path / "list.m3u8", "a.mp3\n");
	auto items = read_playlist(folder.path / "list.m3u8");
	CHECK(items && items->size() == 1 && (*items)[0].location == (folder.path / "a.mp3").wstring());
	CHECK(!read_playlist(folder.path / "missing.m3u8"));
	CHECK(!read_playlist(folder.path / "list.txt"));
}

void a_file_writes_in_its_extensions_format() {
	temporary_folder folder;
	std::vector<playlist_item> items = {{(folder.path / "a.mp3").wstring(), L"A", 5.0}};
	CHECK(write_playlist(folder.path / "out.xspf", items));
	CHECK(test::read_text(folder.path / "out.xspf").find("<location>a.mp3</location>") != std::string::npos);
	CHECK(read_playlist(folder.path / "out.xspf") == items);
	CHECK(!write_playlist(folder.path / "out.txt", items));
	CHECK(!std::filesystem::exists(folder.path / "out.txt"));
}

void only_files_in_the_folder_or_under_it_are_relative() {
	CHECK(location_in_folder(L"C:\\lists\\a.mp3", L"C:\\lists") == std::filesystem::path(L"a.mp3"));
	CHECK(location_in_folder(L"C:\\lists\\sub\\a.mp3", L"C:\\lists\\") == std::filesystem::path(L"sub\\a.mp3"));
	CHECK(!location_in_folder(L"C:\\other\\a.mp3", L"C:\\lists"));
	CHECK(!location_in_folder(L"D:\\lists\\a.mp3", L"C:\\lists"));
	CHECK(!location_in_folder(L"http://x/a.mp3", L"C:\\lists"));
}

}

int main() {
	const test::test_case tests[] = {
		{"the_extension_picks_the_format", the_extension_picks_the_format},
		{"every_registered_playlist_type_has_a_format", every_registered_playlist_type_has_a_format},
		{"a_file_reads_relative_to_its_folder", a_file_reads_relative_to_its_folder},
		{"a_file_writes_in_its_extensions_format", a_file_writes_in_its_extensions_format},
		{"only_files_in_the_folder_or_under_it_are_relative", only_files_in_the_folder_or_under_it_are_relative},
	};
	return test::run_tests(tests);
}
