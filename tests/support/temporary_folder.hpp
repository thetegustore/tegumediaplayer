#pragma once

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace tegu::test {

// A new folder under the temporary folder that is deleted with everything in it after the test
struct temporary_folder {
	std::filesystem::path path;

	temporary_folder() {
		// Folders made in the same millisecond differ by the count
		static std::atomic<unsigned> count = 0;
		wchar_t name[64];
		swprintf(name, std::size(name), L"tegu_test_%lu_%llu_%u", GetCurrentProcessId(), GetTickCount64(), count++);
		path = std::filesystem::temp_directory_path() / name;
		std::filesystem::create_directories(path);
	}
	~temporary_folder() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
};

inline void write_text(const std::filesystem::path& path, const std::string& text) {
	std::ofstream(path, std::ios::binary) << text;
}

inline std::string read_text(const std::filesystem::path& path) {
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), {});
}

}
