#include "util/file_bytes.hpp"

#include <windows.h>

#include <fstream>
#include <iterator>
#include <system_error>

namespace tegu {

std::optional<std::vector<uint8_t>> read_file_bytes(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	if (!file)
		return std::nullopt;
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (file.bad())
		return std::nullopt;
	return bytes;
}

bool write_file_bytes(const std::filesystem::path& path, std::string_view bytes) {
	if (path.empty())
		return false;

	// Written beside the file first, so a failed write leaves the old file whole
	std::error_code error;
	std::filesystem::create_directories(path.parent_path(), error);
	std::filesystem::path temporary = path;
	temporary += L".tmp";
	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		out.write(bytes.data(), std::streamsize(bytes.size()));
		if (!out.flush()) {
			out.close();
			std::filesystem::remove(temporary, error);
			return false;
		}
	}
	if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		std::filesystem::remove(temporary, error);
		return false;
	}
	return true;
}

}
