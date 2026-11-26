// File paths as URIs and back, with names that need percent-encoding in UTF-8

#include "util/file_uri.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

void schemes_are_told_from_drive_letters() {
	CHECK(has_uri_scheme(L"http://example.com/a.mp3"));
	CHECK(has_uri_scheme(L"file:///C:/a.mp3"));
	CHECK(has_uri_scheme(L"rtsp+tcp://host/x"));
	CHECK(!has_uri_scheme(L"C:\\a.mp3"));
	CHECK(!has_uri_scheme(L"C:/a.mp3"));
	CHECK(!has_uri_scheme(L"music/a.mp3"));
	CHECK(!has_uri_scheme(L"1http://x"));
	CHECK(!has_uri_scheme(L""));
}

void paths_become_file_uris_in_utf8() {
	CHECK(file_uri(L"C:\\My Music\\a#1 %.mp3") == L"file:///C:/My%20Music/a%231%20%25.mp3");
	CHECK(file_uri(L"C:\\\U000000E9\U00003042.mp3") == L"file:///C:/%C3%A9%E3%81%82.mp3");
	CHECK(file_uri(L"\\\\server\\share\\x y.mp3") == L"file://server/share/x%20y.mp3");
	CHECK(file_uri(L"sub dir\\a.mp3") == L"sub%20dir/a.mp3");
}

void file_uris_become_paths() {
	CHECK(path_from_uri(L"file:///C:/My%20Music/a%231.mp3", L"D:\\") == std::filesystem::path(L"C:\\My Music\\a#1.mp3"));
	CHECK(path_from_uri(L"file:///C:/%C3%A9%E3%81%82.mp3", L"D:\\") == std::filesystem::path(L"C:\\\U000000E9\U00003042.mp3"));
	CHECK(path_from_uri(L"FILE://localhost/C:/a.mp3", L"D:\\") == std::filesystem::path(L"C:\\a.mp3"));
	CHECK(path_from_uri(L"file:///C|/a.mp3", L"D:\\") == std::filesystem::path(L"C:\\a.mp3"));
	CHECK(path_from_uri(L"file://server/share/x%20y.mp3", L"D:\\") == std::filesystem::path(L"\\\\server\\share\\x y.mp3"));
}

void references_resolve_against_the_folder() {
	CHECK(path_from_uri(L"sub%20dir/a.mp3", L"D:\\lists") == std::filesystem::path(L"D:\\lists\\sub dir\\a.mp3"));
	CHECK(path_from_uri(L"../a.mp3", L"D:\\lists") == std::filesystem::path(L"D:\\a.mp3"));
}

void other_schemes_are_no_files() {
	CHECK(!path_from_uri(L"http://example.com/a.mp3", L"D:\\"));
}

void a_path_comes_back_as_it_went() {
	for (const wchar_t* path : {L"C:\\a\\b c\\d#e%f.mkv", L"\\\\nas\\media\\\U00003042\\x.flac"})
		CHECK(path_from_uri(file_uri(path), L"D:\\") == std::filesystem::path(path));
}

}

int main() {
	const test::test_case tests[] = {
		{"schemes_are_told_from_drive_letters", schemes_are_told_from_drive_letters},
		{"paths_become_file_uris_in_utf8", paths_become_file_uris_in_utf8},
		{"file_uris_become_paths", file_uris_become_paths},
		{"references_resolve_against_the_folder", references_resolve_against_the_folder},
		{"other_schemes_are_no_files", other_schemes_are_no_files},
		{"a_path_comes_back_as_it_went", a_path_comes_back_as_it_went},
	};
	return test::run_tests(tests);
}
