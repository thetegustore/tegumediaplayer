#pragma once

#include "playlist/playlist.hpp"
#include "util/ui_string.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tegu {

// A kind of playlist file, which a file's extension picks
struct playlist_format {
	string_id name;             // for the save dialog
	std::string_view extension; // as file_extension() gives it

	// The items in the bytes of a file, with relative locations resolved against the folder. Nothing
	// when the bytes aren't a playlist of the format.
	std::optional<std::vector<playlist_item>> (*read)(std::span<const uint8_t> bytes, const std::filesystem::path& folder);

	// The bytes of a file in the folder that lists the items. Files in the folder or under it are
	// written relative to it, so the folder can move with the playlist.
	std::string (*write)(std::span<const playlist_item> items, const std::filesystem::path& folder);
};

// The formats in the order the save dialog offers them
std::span<const playlist_format* const> playlist_formats();

// The format of the file's extension, or null for a file that isn't a playlist
const playlist_format* find_playlist_format(const std::filesystem::path& file);

// The items of the playlist file. Nothing when the file can't be read or doesn't hold a playlist of
// its extension's format, such as an HLS stream in an .m3u8 file, which plays as media.
std::optional<std::vector<playlist_item>> read_playlist(const std::filesystem::path& file);

// Writes the items to the file in its extension's format. Returns false for an extension of no
// format, and when the file can't be written.
bool write_playlist(const std::filesystem::path& file, std::span<const playlist_item> items);

// The location of a file in the folder or under it, relative to the folder. Nothing for a URL and for
// a file elsewhere.
std::optional<std::filesystem::path> location_in_folder(const std::wstring& location, const std::filesystem::path& folder);

}
