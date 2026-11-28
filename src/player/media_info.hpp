#pragma once

#include "player/replay_gain.hpp"
#include "ui_strings.hpp"
#include "util/pixel_image.hpp"
#include "util/text_compare.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tegu {

// The largest width and height the description keeps of cover art
inline constexpr int cover_size = 512;

// A labeled value for people to read, such as "Codec" and "H.264"
struct info_field {
	std::wstring name;
	std::wstring value;
	std::wstring key = {}; // for a tag, the key the file stores it under, when the plugin gives one

	bool operator==(const info_field&) const = default;
};

// What one stream of a file holds
struct stream_info {
	int index = 0;     // in the file
	std::wstring kind; // such as "Video" or "Audio"
	std::vector<info_field> fields;
};

// What a media file holds, described for people to read
struct media_info {
	std::wstring path;
	pixel_image cover;                // the file's cover art, scaled to fit cover_size, if it has any
	std::vector<info_field> file;     // the file as a whole and its container
	std::vector<info_field> tags;     // the file's own tags, such as its title
	replay_gain_tags replay_gain;     // the loudness the tags give
	std::vector<info_field> chapters; // the start time of each, then its title
	std::vector<info_field> sub_tracks; // the name of each, then anything about it, such as its length
	std::vector<stream_info> streams;
};

// The value of the info's tag with the name, whatever its case, or empty when it has none
inline std::wstring tag_value(const media_info& info, std::wstring_view name) {
	for (const info_field& tag : info.tags) {
		if (equal_ignoring_case(tag.name, name))
			return tag.value;
	}
	return {};
}

// The name the player shows for the media, from the tags: "Artist - Title", or the title alone for
// media without an artist. Empty for media without a title.
inline std::wstring tagged_title(const media_info& info, std::wstring_view title) {
	if (title.empty())
		return {};
	std::wstring artist = tag_value(info, L"Artist");
	return artist.empty() ? std::wstring(title) : format_ui_string(str::media_info::artist_title, artist, title);
}

inline std::wstring tagged_title(const media_info& info) {
	return tagged_title(info, tag_value(info, L"Title"));
}

}
