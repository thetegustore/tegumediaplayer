#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace tegu {

// The whole file, or nothing when it can't be read
std::optional<std::vector<uint8_t>> read_file_bytes(const std::filesystem::path& path);

// Replaces the file with the bytes, creating its folder when needed. Returns false when the file
// can't be written, and then it keeps what it held.
bool write_file_bytes(const std::filesystem::path& path, std::string_view bytes);

}
