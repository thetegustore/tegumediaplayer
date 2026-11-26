#include "player/folder_cover.hpp"

#include "util/file_bytes.hpp"
#include "util/file_uri.hpp"
#include "util/picture_bytes.hpp"

#include <filesystem>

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

}

void add_folder_cover(media_info& info) {
	if (!info.cover.empty() || info.path.empty() || has_uri_scheme(info.path))
		return;
	std::filesystem::path folder = std::filesystem::path(info.path).parent_path();
	for (const wchar_t* name : cover_names) {
		std::error_code error;
		std::filesystem::path picture = folder / name;
		if (!std::filesystem::is_regular_file(picture, error))
			continue;
		if (std::optional<std::vector<uint8_t>> bytes = read_file_bytes(picture))
			info.cover = decode_picture(*bytes, cover_size);
		return;
	}
}

}
