// The cover picture a file gets from the pictures kept next to it, and the order they come in

#include "player/folder_cover.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "util/png_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <filesystem>

using namespace tegu;

namespace {

constexpr uint32_t red = 0xffff0000;
constexpr uint32_t green = 0xff00ff00;
constexpr uint32_t blue = 0xff0000ff;

// Writes a one-pixel picture in the color, given as 0xAARRGGBB. The file's extension doesn't have
// to be .png, since the picture is read by what it holds.
void write_picture(const std::filesystem::path& path, uint32_t color) {
	CHECK(write_png(path.c_str(), reinterpret_cast<const uint8_t*>(&color), 1, 1, 4));
}

// The color of the cover the file gets, or 0 for none
uint32_t cover_color(const std::filesystem::path& file, const std::filesystem::path& playlist = {}) {
	media_info info;
	info.path = file.wstring();
	add_folder_cover(info, playlist.wstring());
	return info.cover.empty() ? 0 : info.cover.pixels[0];
}

void a_picture_named_like_the_file_comes_first() {
	test::temporary_folder folder;
	write_picture(folder.path / "song.png", red);
	write_picture(folder.path / "list.png", green);
	write_picture(folder.path / "cover.png", blue);
	CHECK(cover_color(folder.path / "song.mp3", folder.path / "list.m3u") == red);
}

void a_picture_named_like_the_playlist_comes_before_the_folders() {
	test::temporary_folder folder;
	write_picture(folder.path / "list.png", green);
	write_picture(folder.path / "cover.png", blue);
	CHECK(cover_color(folder.path / "song.mp3", folder.path / "list.m3u") == green);
}

// The playlist's picture is the one beside the playlist, wherever the files of its items are
void the_playlists_picture_is_beside_the_playlist() {
	test::temporary_folder folder;
	std::filesystem::create_directories(folder.path / "music");
	std::filesystem::create_directories(folder.path / "lists");
	write_picture(folder.path / "lists" / "list.png", green);
	write_picture(folder.path / "music" / "cover.png", blue);
	CHECK(cover_color(folder.path / "music" / "song.mp3", folder.path / "lists" / "list.m3u") == green);
	CHECK(cover_color(folder.path / "music" / "song.mp3") == blue);
}

void the_folders_picture_comes_last() {
	test::temporary_folder folder;
	write_picture(folder.path / "cover.png", blue);
	CHECK(cover_color(folder.path / "song.mp3") == blue);
	CHECK(cover_color(folder.path / "song.mp3", folder.path / "list.m3u") == blue);
}

void a_name_has_the_extension_of_a_picture() {
	for (const wchar_t* extension : {L".png", L".jpg", L".jpeg", L".gif", L".bmp"}) {
		test::temporary_folder folder;
		write_picture(folder.path / (std::wstring(L"song") + extension), red);
		CHECK(cover_color(folder.path / "song.mp3") == red);
	}
	test::temporary_folder folder;
	test::write_text(folder.path / "song.txt", "not a picture");
	write_picture(folder.path / "cover.png", blue);
	CHECK(cover_color(folder.path / "song.mp3") == blue);
}

void a_file_that_has_a_name_with_dots_keeps_them() {
	test::temporary_folder folder;
	write_picture(folder.path / "song.v2.png", red);
	write_picture(folder.path / "song.png", green);
	CHECK(cover_color(folder.path / "song.v2.vgz") == red);
}

void without_a_picture_there_is_no_cover() {
	test::temporary_folder folder;
	CHECK(cover_color(folder.path / "song.mp3", folder.path / "list.m3u") == 0);
	CHECK(cover_color(L"") == 0);
	write_picture(folder.path / "song.png", red);
	CHECK(cover_color(L"https://example.com/song.mp3", folder.path / "list.m3u") == 0);
}

void a_file_with_a_cover_of_its_own_keeps_it() {
	test::temporary_folder folder;
	write_picture(folder.path / "song.png", red);
	media_info info;
	info.path = (folder.path / "song.mp3").wstring();
	info.cover.pixels = {green};
	info.cover.width = 1;
	info.cover.height = 1;
	add_folder_cover(info);
	CHECK(info.cover.pixels.size() == 1 && info.cover.pixels[0] == green);
}

}

int main() {
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"a_picture_named_like_the_file_comes_first", a_picture_named_like_the_file_comes_first},
		{"a_picture_named_like_the_playlist_comes_before_the_folders", a_picture_named_like_the_playlist_comes_before_the_folders},
		{"the_playlists_picture_is_beside_the_playlist", the_playlists_picture_is_beside_the_playlist},
		{"the_folders_picture_comes_last", the_folders_picture_comes_last},
		{"a_name_has_the_extension_of_a_picture", a_name_has_the_extension_of_a_picture},
		{"a_file_that_has_a_name_with_dots_keeps_them", a_file_that_has_a_name_with_dots_keeps_them},
		{"without_a_picture_there_is_no_cover", without_a_picture_there_is_no_cover},
		{"a_file_with_a_cover_of_its_own_keeps_it", a_file_with_a_cover_of_its_own_keeps_it},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
