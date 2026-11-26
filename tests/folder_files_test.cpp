// Listing a folder's files for a playlist: the filter, the order File Explorer sorts names in, and
// subfolders

#include "playlist/folder_files.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <string>

using namespace tegu;
using test::temporary_folder;
using test::write_text;

namespace {

std::wstring names(const std::vector<std::filesystem::path>& files, const std::filesystem::path& folder) {
	std::wstring out;
	for (const std::filesystem::path& file : files)
		out += file.lexically_relative(folder).wstring() + L";";
	return out;
}

bool mp3(std::string_view extension) {
	return extension == "mp3";
}

void files_come_in_explorers_order_through_the_filter() {
	temporary_folder folder;
	for (const char* name : {"track 10.mp3", "track 2.mp3", "Track 1.MP3", "cover.jpg", "notes.txt"})
		write_text(folder.path / name, "x");
	CHECK(names(files_in_folder(folder.path, mp3, false), folder.path) == L"Track 1.MP3;track 2.mp3;track 10.mp3;");
}

void subfolders_follow_the_files_when_asked() {
	temporary_folder folder;
	std::filesystem::create_directories(folder.path / "disc 2");
	std::filesystem::create_directories(folder.path / "disc 10");
	write_text(folder.path / "b.mp3", "x");
	write_text(folder.path / "disc 2" / "a.mp3", "x");
	write_text(folder.path / "disc 10" / "a.mp3", "x");
	CHECK(names(files_in_folder(folder.path, mp3, true), folder.path) == L"b.mp3;disc 2\\a.mp3;disc 10\\a.mp3;");
	CHECK(names(files_in_folder(folder.path, mp3, false), folder.path) == L"b.mp3;");
}

void a_missing_folder_has_no_files() {
	CHECK(files_in_folder(L"Z:\\does\\not\\exist", mp3, true).empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"files_come_in_explorers_order_through_the_filter", files_come_in_explorers_order_through_the_filter},
		{"subfolders_follow_the_files_when_asked", subfolders_follow_the_files_when_asked},
		{"a_missing_folder_has_no_files", a_missing_folder_has_no_files},
	};
	return test::run_tests(tests);
}
