#include "playlist/playlist_file.hpp"

#include "playlist/formats/formats.hpp"
#include "plugins/plugin_catalog.hpp"
#include "util/file_bytes.hpp"
#include "util/file_uri.hpp"

namespace tegu {

namespace {

constexpr const playlist_format* formats[] = {&xspf_format, &m3u8_format, &m3u_format};

}

std::span<const playlist_format* const> playlist_formats() {
	return formats;
}

const playlist_format* find_playlist_format(const std::filesystem::path& file) {
	std::string extension = file_extension(file);
	for (const playlist_format* format : formats) {
		if (format->extension == extension)
			return format;
	}
	return nullptr;
}

std::optional<std::vector<playlist_item>> read_playlist(const std::filesystem::path& file) {
	const playlist_format* format = find_playlist_format(file);
	if (!format)
		return std::nullopt;
	std::optional<std::vector<uint8_t>> bytes = read_file_bytes(file);
	if (!bytes)
		return std::nullopt;
	return format->read(*bytes, std::filesystem::absolute(file).parent_path());
}

bool write_playlist(const std::filesystem::path& file, std::span<const playlist_item> items) {
	const playlist_format* format = find_playlist_format(file);
	if (!format)
		return false;
	return write_file_bytes(file, format->write(items, std::filesystem::absolute(file).parent_path()));
}

std::optional<std::filesystem::path> location_in_folder(const std::wstring& location, const std::filesystem::path& folder) {
	if (location.empty() || has_uri_scheme(location))
		return std::nullopt;
	std::filesystem::path relative = std::filesystem::path(location).lexically_normal().lexically_relative(folder.lexically_normal());
	if (relative.empty() || relative.is_absolute() || *relative.begin() == L"..")
		return std::nullopt;
	return relative;
}

}
