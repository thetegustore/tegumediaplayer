#include "player/folder_cover.hpp"

#include "util/file_bytes.hpp"
#include "util/file_uri.hpp"
#include "util/picture_bytes.hpp"

#include <filesystem>
#include <iterator>
#include <optional>

namespace tegu {

namespace {

// The names a folder's cover picture goes by, the first found winning, as VLC's folder art finder
// (modules/meta_engine/folder.c) looks for them
constexpr const wchar_t* cover_names[] = {
	L"Folder.jpg",
	L"Folder.png",
	L"AlbumArtSmall.jpg",
	L"AlbumArt.jpg",
	L"Album.jpg",
	L".folder.png",
	L"cover.jpg",
	L"cover.png",
	L"cover.gif",
	L"front.jpg",
	L"front.png",
	L"front.gif",
	L"front.bmp",
	L"thumb.jpg",
};

// The extensions of a picture that has the name of a file
constexpr const wchar_t* picture_extensions[] = {L".png", L".jpg", L".jpeg", L".gif", L".bmp"};

bool is_file(const std::filesystem::path& path) {
	std::error_code error;
	return std::filesystem::is_regular_file(path, error);
}

// The first picture beside the file that has its name, with a picture's extension in place of the
// file's
std::optional<std::filesystem::path> picture_named_like(const std::filesystem::path& file) {
	for (const wchar_t* extension : picture_extensions) {
		std::filesystem::path picture = file;
		picture.replace_extension(extension);
		if (is_file(picture))
			return picture;
	}
	return std::nullopt;
}

}

void add_folder_cover(media_info& info, const std::wstring& playlist) {
	if (!info.cover.empty() || info.path.empty() || has_uri_scheme(info.path))
		return;
	std::filesystem::path file = info.path;
	std::optional<std::filesystem::path> picture = picture_named_like(file);
	if (!picture && !playlist.empty() && !has_uri_scheme(playlist))
		picture = picture_named_like(playlist);
	for (size_t i = 0; !picture && i < std::size(cover_names); i++) {
		std::filesystem::path candidate = file.parent_path() / cover_names[i];
		if (is_file(candidate))
			picture = candidate;
	}
	if (!picture)
		return;
	if (std::optional<std::vector<uint8_t>> bytes = read_file_bytes(*picture))
		info.cover = decode_picture(*bytes, cover_size);
}

}
