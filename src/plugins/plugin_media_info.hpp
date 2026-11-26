#pragma once

#include "player/media_info.hpp"
#include "plugins/plugin_process.hpp"

#include <tegu/message.h>

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tegu {

// What a plugin's media message says a file holds. Audio and video are missing where the file has
// none.
struct plugin_media {
	double duration = -1; // seconds, or a negative number when unknown

	int sample_rate = 0;
	int channels = 0;
	uint32_t channel_mask = 0;
	int audio_track_count = 0;

	int width = 0;
	int height = 0;
	uint32_t pixel_format = 0; // tegu_pixel_format
	uint8_t color_primaries = 2;
	uint8_t color_transfer = 2;
	uint8_t color_matrix = 2;
	bool full_range = false;
	double frame_rate = 0;

	int sub_track_count = 0;
};

// The media message's fields
plugin_media read_plugin_media(const record_reader& fields);

// What the messages a plugin posted about a file it opened say about the file, gathered as they come,
// while it opens and while it plays
class plugin_file_messages {
public:
	// Takes a message. Returns whether it changes what the file is described as, which a message of
	// a type the player doesn't know, or a damaged one, doesn't.
	bool take(std::span<const uint8_t> bytes);

	bool has_media() const { return m_media.has_value(); }
	const plugin_media& media() const { return *m_media; }

	// The reason of the last error message, or empty
	const std::string& error() const { return m_error; }

	// The file described for people to read: what the plugin told, with the facts every file has. A
	// sub-track's artist and cover art take the place of the file's.
	media_info info(const std::wstring& path, const std::string& plugin_name, int sub_track) const;

	// The name and language of an audio track, from 0, such as "Commentary eng", or empty for a
	// track the plugin didn't name
	std::wstring audio_track_name(int index) const;

	// The bytes of the picture file the plugin gave as the cover of the sub-track, or else of the
	// file. Empty when it gave none.
	const std::vector<uint8_t>& cover_bytes(int sub_track) const;

private:
	struct sub_track {
		std::wstring name;
		std::wstring details;
		std::wstring artist;
	};

	std::optional<plugin_media> m_media;
	std::string m_error;
	std::vector<info_field> m_file;
	std::vector<info_field> m_tags;
	std::vector<info_field> m_audio;
	std::vector<info_field> m_video;
	std::vector<info_field> m_chapters;
	std::map<int, sub_track> m_sub_tracks;
	std::map<int, std::wstring> m_audio_tracks;
	std::vector<uint8_t> m_cover;                     // the file's
	std::map<int, std::vector<uint8_t>> m_sub_covers; // each sub-track's
};

// Waits for the plugin process's reply to an open command, and takes the messages about the file
// the plugin posted before it into the messages. Each reply comes within the time to open a file.
// Returns nothing when the wake event is set, the process ends or the time runs out.
std::optional<plugin_process::reply> wait_for_open(plugin_process& process, HANDLE wake, plugin_file_messages& messages);

// A message reply's message about a file, or nothing for another reply
std::optional<std::span<const uint8_t>> file_message(const plugin_process::reply& reply);

}
