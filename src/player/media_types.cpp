#include "player/media_types.hpp"

#include "media_type_lists.hpp"

#include <algorithm>

namespace tegu {

std::span<const std::string_view> audio_extensions() {
	return tegu::audio_extensions_list;
}

std::span<const std::string_view> video_extensions() {
	return tegu::video_extensions_list;
}

std::span<const std::string_view> playlist_extensions() {
	return tegu::playlist_extensions_list;
}

bool is_media_extension(std::string_view extension) {
	return std::ranges::find(audio_extensions(), extension) != audio_extensions().end() || std::ranges::find(video_extensions(), extension) != video_extensions().end();
}

}
