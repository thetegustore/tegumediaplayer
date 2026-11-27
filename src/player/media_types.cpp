#include "player/media_types.hpp"

#include "media_type_lists.hpp"

namespace tegu {

std::span<const std::string_view> playlist_extensions() {
	return tegu::playlist_extensions_list;
}

}
