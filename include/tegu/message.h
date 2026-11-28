#pragma once

// Messages between Tegu Media Player and plugin DLLs, for everything but the audio, video and
// pictures, which plain functions pass.
//
// A message is a type and a list of fields, and each field says its ID, the type of its value and
// its length. A reader takes the fields it knows that have the type it expects, and steps over the
// rest, so a player and a plugin built at different times still understand each other:
// - A field or message type, once given a number, keeps it and its meaning for good. A change of
//   type or meaning takes a new number.
// - Every field may be missing, and a missing field means its default.
// - A field of an unexpected type counts as missing.
// - A message of a type the reader doesn't know is ignored.
// When one side needs to know whether the other handles a message, it looks it up in the list of
// message types the other sends when the plugin loads.
//
// The bytes are little-endian:
//   message: type (u32), size of the fields (u32), fields
//   field:   ID (u16), value type (u8), 0 (u8), length of the value (u32), value

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace tegudetail {

constexpr uint32_t read_u32(const uint8_t* p) {
	return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

constexpr uint64_t read_u64(const uint8_t* p) {
	return uint64_t(read_u32(p)) | uint64_t(read_u32(p + 4)) << 32;
}

}

namespace tegu {

enum class value_type : uint8_t {
	boolean = 1, // 1 byte, 0 or 1
	integer = 2, // 8 bytes, signed
	number = 3,  // 8 bytes, a double
	text = 4,    // UTF-8, without a closing null
	bytes = 5,
	record = 6,  // fields, as a message holds them
	pointer = 7, // 8 bytes, an address that is valid only in the process that sent it
};

inline constexpr size_t message_header_size = 8;
inline constexpr size_t field_header_size = 8;

// Writes a message, a field at a time. A record field holds the fields added between begin_record
// and end_record.
class message_writer {
public:
	constexpr explicit message_writer(uint32_t type) {
		put(type, 4);
		put(0, 4);
	}

	constexpr void add_bool(uint16_t id, bool value) {
		header(id, value_type::boolean, 1);
		m_bytes.push_back(value ? 1 : 0);
	}

	constexpr void add_int(uint16_t id, int64_t value) {
		header(id, value_type::integer, 8);
		put(uint64_t(value), 8);
	}

	constexpr void add_number(uint16_t id, double value) {
		header(id, value_type::number, 8);
		put(std::bit_cast<uint64_t>(value), 8);
	}

	constexpr void add_text(uint16_t id, std::string_view value) {
		header(id, value_type::text, uint32_t(value.size()));
		for (char c : value)
			m_bytes.push_back(uint8_t(c));
	}

	constexpr void add_bytes(uint16_t id, std::span<const uint8_t> value) {
		header(id, value_type::bytes, uint32_t(value.size()));
		m_bytes.insert(m_bytes.end(), value.begin(), value.end());
	}

	void add_pointer(uint16_t id, const void* value) {
		header(id, value_type::pointer, 8);
		put(uint64_t(reinterpret_cast<uintptr_t>(value)), 8);
	}

	constexpr void begin_record(uint16_t id) {
		header(id, value_type::record, 0);
		m_records.push_back(m_bytes.size());
	}

	constexpr void end_record() {
		size_t start = m_records.back();
		m_records.pop_back();
		patch(start - 4, uint32_t(m_bytes.size() - start));
	}

	// The whole message
	constexpr const std::vector<uint8_t>& bytes() {
		patch(4, uint32_t(m_bytes.size() - message_header_size));
		return m_bytes;
	}

private:
	constexpr void put(uint64_t value, int size) {
		for (int i = 0; i < size; i++)
			m_bytes.push_back(uint8_t(value >> (8 * i)));
	}

	constexpr void patch(size_t at, uint32_t value) {
		for (int i = 0; i < 4; i++)
			m_bytes[at + size_t(i)] = uint8_t(value >> (8 * i));
	}

	constexpr void header(uint16_t id, value_type type, uint32_t length) {
		put(id, 2);
		m_bytes.push_back(uint8_t(type));
		m_bytes.push_back(0);
		put(length, 4);
	}

	std::vector<uint8_t> m_bytes;
	std::vector<size_t> m_records; // where the open records' values start
};

// One field as a reader finds it
struct field_view {
	uint16_t id = 0;
	value_type type = value_type::boolean;
	std::span<const uint8_t> value;
};

// The fields of a message or a record, which come from a side nothing has checked. Every length is
// checked before use, and the getters return nothing for a field that is missing, has another type
// or has the wrong length for its type. Where a field comes more than once, the getters take the
// first, and each() visits all of them.
class record_reader {
public:
	record_reader() = default;

	// The fields in the bytes, or nothing when a field doesn't fit them
	static std::optional<record_reader> parse(std::span<const uint8_t> bytes) {
		for (size_t at = 0; at < bytes.size();) {
			if (bytes.size() - at < field_header_size)
				return std::nullopt;
			uint32_t length = tegudetail::read_u32(bytes.data() + at + 4);
			if (length > bytes.size() - at - field_header_size)
				return std::nullopt;
			at += field_header_size + length;
		}
		record_reader reader;
		reader.m_bytes = bytes;
		return reader;
	}

	class iterator {
	public:
		explicit iterator(std::span<const uint8_t> rest) : m_rest(rest) {}
		field_view operator*() const {
			return {uint16_t(m_rest[0] | (m_rest[1] << 8)), value_type(m_rest[2]), m_rest.subspan(field_header_size, tegudetail::read_u32(m_rest.data() + 4))};
		}
		iterator& operator++() {
			m_rest = m_rest.subspan(field_header_size + tegudetail::read_u32(m_rest.data() + 4));
			return *this;
		}
		bool operator==(const iterator& other) const { return m_rest.data() == other.m_rest.data(); }

	private:
		std::span<const uint8_t> m_rest;
	};
	iterator begin() const { return iterator(m_bytes); }
	iterator end() const { return iterator(m_bytes.subspan(m_bytes.size())); }

	std::optional<bool> get_bool(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::boolean, 1);
		return f ? std::optional<bool>(f->value[0] != 0) : std::nullopt;
	}

	std::optional<int64_t> get_int(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::integer, 8);
		return f ? std::optional<int64_t>(int64_t(tegudetail::read_u64(f->value.data()))) : std::nullopt;
	}

	std::optional<double> get_number(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::number, 8);
		return f ? std::optional<double>(std::bit_cast<double>(tegudetail::read_u64(f->value.data()))) : std::nullopt;
	}

	std::optional<std::string_view> get_text(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::text, std::nullopt);
		return f ? std::optional<std::string_view>(text_of(*f)) : std::nullopt;
	}

	std::optional<std::span<const uint8_t>> get_bytes(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::bytes, std::nullopt);
		return f ? std::optional<std::span<const uint8_t>>(f->value) : std::nullopt;
	}

	// A record that doesn't parse counts as missing
	std::optional<record_reader> get_record(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::record, std::nullopt);
		return f ? parse(f->value) : std::nullopt;
	}

	void* get_pointer(uint16_t id) const {
		std::optional<field_view> f = find(id, value_type::pointer, 8);
		return f ? reinterpret_cast<void*>(uintptr_t(tegudetail::read_u64(f->value.data()))) : nullptr;
	}

	// Calls visit with each field of the ID and the type, in order
	template <typename Visit>
	void each(uint16_t id, value_type type, Visit&& visit) const {
		for (field_view f : *this) {
			if (f.id == id && f.type == type)
				visit(f);
		}
	}

	// Helpers for each() visitors
	static std::string_view text_of(const field_view& f) { return {reinterpret_cast<const char*>(f.value.data()), f.value.size()}; }
	static std::optional<int64_t> int_of(const field_view& f) {
		return f.value.size() == 8 ? std::optional<int64_t>(int64_t(tegudetail::read_u64(f.value.data()))) : std::nullopt;
	}

	std::span<const uint8_t> bytes() const { return m_bytes; }

private:
	std::optional<field_view> find(uint16_t id, value_type type, std::optional<size_t> length) const {
		for (field_view f : *this) {
			if (f.id != id)
				continue;
			if (f.type != type || (length && f.value.size() != *length))
				return std::nullopt;
			return f;
		}
		return std::nullopt;
	}

	std::span<const uint8_t> m_bytes;
};

// A whole message, whose type the reader looks at before it reads the fields
struct message_reader {
	uint32_t type = 0;
	record_reader fields;

	// The message at the start of the bytes, or nothing when the bytes don't hold a whole one
	static std::optional<message_reader> parse(std::span<const uint8_t> bytes) {
		if (bytes.size() < message_header_size)
			return std::nullopt;
		uint32_t size = tegudetail::read_u32(bytes.data() + 4);
		if (size > bytes.size() - message_header_size)
			return std::nullopt;
		std::optional<record_reader> fields = record_reader::parse(bytes.subspan(message_header_size, size));
		if (!fields)
			return std::nullopt;
		return message_reader{tegudetail::read_u32(bytes.data()), *fields};
	}
};

// The message types, and the fields of each. The comments say which side sends each message.
namespace msg {

enum type : uint32_t {
	// When the plugin loads
	hello = 1,        // player: the message types it handles
	plugin_hello = 2, // plugin: the message types it handles, and its functions

	// The info section of the DLL, which the player reads without running the plugin: one plugin_info,
	// a role for each thing the plugin does, and a settings_info for a plugin with settings
	plugin_info = 3,
	role = 4,
	settings_info = 5,

	settings = 6, // player, to the plugin as a whole: the value of each setting

	// About an open file or visualizer
	open = 7,                // player: the file to open, as the open function's request
	visualize = 8,           // player: the visualizer to open, as its open function's request
	media = 9,               // plugin, while it opens a file: what the file holds
	error = 10,              // plugin, before an open fails: why
	info = 11,               // plugin: a labeled value the media information window shows
	cover = 12,              // plugin: the file's or a sub-track's cover art
	chapter = 13,            // plugin: a chapter of the file
	audio_track = 14,        // plugin: the name and language of an audio track
	sub_track = 15,          // plugin: the name and details of a sub-track
	duration = 16,           // plugin: the length of the media, now known or changed
	repeat = 17,             // player: repeat on or off
	select_audio_track = 18, // player: the audio track to play
	seek_mode = 19,          // player, before it calls seek: how the seek lands
	statistics = 20,         // plugin, while it plays: counts of how playback goes
	frame_info = 21,         // plugin, during read_video: what the frames from this one on carry
	encode = 22,             // player: what to export, as the encoder's open function's request
};

namespace hello_field {
enum : uint16_t {
	handles = 1, // integer, once for each message type the sender handles
	post = 2,    // pointer, the player's tegu_post_function
};
}

namespace plugin_hello_field {
enum : uint16_t {
	handles = 1, // integer, once for each message type the plugin handles
	// Pointers to the plugin's functions, each missing when the plugin has none
	open = 2,             // tegu_open_function
	close = 3,            // tegu_close_function
	read_audio = 4,       // tegu_read_audio_function
	read_video = 5,       // tegu_read_video_function
	seek = 6,             // tegu_seek_function
	message = 7,          // tegu_message_function
	open_visualizer = 8,  // tegu_open_function
	close_visualizer = 9, // tegu_close_function
	render = 10,          // tegu_render_function
	open_encoder = 11,    // tegu_open_function
	encode = 12,          // tegu_encode_function
	close_encoder = 13,   // tegu_close_function
};
}

namespace plugin_info_field {
enum : uint16_t {
	name = 1,    // text
	version = 2, // text
};
}

// What a plugin can do. A player uses a plugin only in the roles it knows.
enum role_kind : int64_t {
	plays_files = 1, // plays the formats it declares
	visualizer = 2,  // draws pictures from the audio while a file without video plays
	encodes = 3,     // writes audio to files of the formats it declares, which the export offers
};

namespace role_field {
enum : uint16_t {
	kind = 1, // integer, a role_kind

	// For plays_files
	extension = 2, // text, once for each extension, without the dot
	priority = 3,  // integer, which orders the plugins that claim the same file
	pattern = 4,   // record of pattern_field, once for each pattern
	fallback = 5,  // boolean, the plugin tries any file, beside the ones it claims

	// For encodes
	format = 6, // record of encoder_format_field, once for each format
};
}

// A file format an encoder writes
namespace encoder_format_field {
enum : uint16_t {
	id = 1,              // text, the same in every version of the plugin, such as "flac"
	name = 2,            // text, as the export window shows it, such as "FLAC"
	extension = 3,       // text, of the files, without the dot
	quality = 4,         // record of quality_field, once for each quality the user can choose
	default_quality = 5, // integer, from 0, 0 when missing
	sample_rate = 6,     // integer, in Hz, once for each rate the format takes, none for any
	max_channels = 7,    // integer, 8 when missing
	holds_tags = 8,      // boolean
	holds_cover = 9,     // boolean
};
}

// What a quality choice sets, which the export window names
enum quality_kind : int64_t {
	bit_depth = 1, // the depth of each sample, with 32 for 32-bit floating point
	bit_rate = 2,  // in kilobits per second
	quality = 3,   // the encoder's own quality scale, where more is better
	lame_vbr = 4,  // LAME's variable bit rate scale, where less is better
};

namespace quality_field {
enum : uint16_t {
	kind = 1,  // integer, a quality_kind
	value = 2, // integer
};
}

// Bytes at an offset in a file that mark it as the plugin's format
namespace pattern_field {
enum : uint16_t {
	offset = 1, // integer, within the first 4096 bytes
	bytes = 2,  // bytes
};
}

namespace settings_info_field {
enum : uint16_t {
	setting = 1, // record of setting_field, once for each setting in the order they show
};
}

// What the user can set, and what the options window shows between the settings
enum setting_kind : int64_t {
	toggle = 0,  // a boolean value
	number = 1,  // a number value within the minimum and the maximum
	choice = 2,  // an integer value, the index of the chosen name
	text = 3,    // a text value
	file = 4,    // a text value, the UTF-8 path of a file, empty until one is picked
	folder = 5,  // a text value, the UTF-8 path of a folder, empty until one is picked
	label = 6,   // a line of text, without a value
	group = 7,   // a heading over the settings after it, without a value
	group_end = 8,
};

namespace setting_field {
enum : uint16_t {
	id = 1,         // text, names the value in the player's settings file
	label = 2,      // text, what the options window calls it
	kind = 3,       // integer, a setting_kind
	value_type = 4, // integer, the value_type of its values, which a player that doesn't know the kind edits
	minimum = 5,    // number
	maximum = 6,    // number
	step = 7,       // number, what the arrows beside a number add or take away
	default_value = 8, // of the setting's value_type
	choice = 9,     // text, once for each name of a choice
	filter_name = 10,     // text, the name of the files a file setting picks
	filter_patterns = 11, // text, such as "*.wav;*.wdb"
	help = 12,      // text, what the options window shows when the pointer rests on the setting's question mark
};
}

namespace settings_field {
enum : uint16_t {
	value = 1, // record of setting_value_field, once for each setting
};
}

namespace setting_value_field {
enum : uint16_t {
	id = 1,    // text
	value = 2, // of the setting's value_type
};
}

namespace open_field {
enum : uint16_t {
	path = 1,         // text, UTF-8
	sub_track = 2,    // integer, from 0, which the first open of a file always has
	d3d11_device = 3, // pointer, the ID3D11Device on the graphics card that shows video, missing without one
};
}

namespace visualize_field {
enum : uint16_t {
	d3d11_device = 1, // pointer, the ID3D11Device to draw with
};
}

namespace media_field {
enum : uint16_t {
	duration = 1,          // number, seconds, missing when unknown
	sample_rate = 2,       // integer, missing for a file without audio
	channels = 3,          // integer
	channel_mask = 4,      // integer, speaker positions as in WAVEFORMATEXTENSIBLE, 0 for the usual layout of the channels, read without speaker
	audio_track_count = 5, // integer
	width = 6,             // integer, missing for a file without video
	height = 7,            // integer
	pixel_format = 8,      // integer, a tegu_pixel_format, which a plugin whose format has one sends beside video_format
	color_primaries = 9,   // integer, ITU-T H.273 code points
	color_transfer = 10,
	color_matrix = 11,
	full_range = 12,       // boolean, for YUV
	frame_rate = 13,       // number
	sub_track_count = 14,  // integer
	rotation = 15,         // integer, clockwise quarter turns that show the video upright
	video_format = 16,     // record of video_format_field, in place of pixel_format for players that know it
	audio_track = 17,      // integer, the audio track that plays from the open, from 0, which is the one when missing
	video_stream = 18,     // integer, the index of the stream that plays as the video, among the streams info messages name
	speaker = 19,          // integer, a tegu_speaker, once for each channel in order, in place of channel_mask for players that know it
	pixel_aspect_ratio = 20, // number, the width of a pixel over its height, 1 when missing
	ambisonic = 21,        // record of ambisonic_field, for ambisonic audio in place of speaker
};
}

// Ambisonic audio description, in place of speaker positions
namespace ambisonic_field {
enum : uint16_t {
	order = 1,         // integer, from 1 (order N has (N + 1)^2 ambisonic channels)
	ordering = 2,      // integer, a tegu_ambisonic_order_scheme
	normalization = 3, // integer, a tegu_ambisonic_normalization
	extra_stereo = 4,  // boolean, a head-locked stereo pair follows the ambisonic channels
};
}

// The format of the video, which describes it more fully than pixel_format does. A player that
// reads it uses it in place of pixel_format.
namespace video_format_field {
enum : uint16_t {
	layout = 1,         // integer, a tegu_video_layout
	gpu = 2,            // boolean, the frames are textures on the GPU
	bit_depth = 3,      // integer, 8 to 16, 8 when missing
	bit_shift = 4,      // integer, 0 when missing
	chroma_shift_x = 5, // integer, 0 when missing
	chroma_shift_y = 6, // integer, 0 when missing
};
}

// What the frames from the one that read_video returns on carry, which the plugin posts during
// read_video when a value changes. Each message holds every value, so one it leaves out is back to
// its default: unspecified, or none.
namespace frame_info_field {
enum : uint16_t {
	chroma_location = 1, // integer, 0 for unspecified, else H.273's chroma_sample_loc_type plus 1: 1 left, 2 center, 3 top left, 4 top, 5 bottom left, 6 bottom
	mastering = 2,       // record of mastering_field, the mastering display of the content
	content_light = 3,   // record of content_light_field
};
}

namespace mastering_field {
enum : uint16_t {
	red_x = 1,         // number, CIE 1931 chromaticity of the display's primaries and white point
	red_y = 2,
	green_x = 3,
	green_y = 4,
	blue_x = 5,
	blue_y = 6,
	white_x = 7,
	white_y = 8,
	min_luminance = 9, // number, nits
	max_luminance = 10,
};
}

namespace content_light_field {
enum : uint16_t {
	max_cll = 1,  // integer, nits of the brightest pixel in the content
	max_fall = 2, // integer, nits of the brightest frame's average
};
}

namespace error_field {
enum : uint16_t {
	text = 1,
};
}

// The groups of the media information window
enum info_group : int64_t {
	file_group = 0,  // the file as a whole, such as its format
	tag_group = 1,   // the file's own tags, such as its title and artist
	audio_group = 2,
	video_group = 3,
};

namespace info_field {
enum : uint16_t {
	group = 1, // integer, an info_group
	name = 2,  // text
	value = 3, // text
	stream = 4, // integer, the index in the file of the stream the value is about, missing for the file as a whole
	kind = 5,   // text, what the media information window calls the stream's kind, such as "Subtitles", for a stream that is neither audio nor video
	key = 6,    // text, for a tag: the key the file stores it under, such as "album_artist", which an export writes. Without it the name is the key.
};
}

namespace cover_field {
enum : uint16_t {
	picture = 1,   // bytes of a picture file, such as a PNG or JPEG file
	sub_track = 2, // integer, the sub-track the picture belongs to, missing for the whole file
};
}

namespace chapter_field {
enum : uint16_t {
	start = 1, // number, seconds from the start of the media
	title = 2, // text
};
}

namespace audio_track_field {
enum : uint16_t {
	index = 1,    // integer, from 0
	name = 2,     // text
	language = 3, // text, such as "jpn"
	stream = 4,   // integer, the index of the track's stream among the streams info messages name
};
}

namespace sub_track_field {
enum : uint16_t {
	index = 1,   // integer, from 0
	name = 2,    // text
	details = 3, // text, such as its length, which the media information window shows beside the name
	artist = 4,  // text
};
}

namespace duration_field {
enum : uint16_t {
	seconds = 1, // number
};
}

namespace repeat_field {
enum : uint16_t {
	on = 1, // boolean
};
}

namespace select_audio_track_field {
enum : uint16_t {
	index = 1, // integer, from 0
};
}

namespace seek_mode_field {
enum : uint16_t {
	fast = 1, // boolean, true to land on a keyframe or the nearest cheap point, false or missing to decode up to the target
};
}

// What only the plugin knows of how playback goes. The player counts the frames it gets itself. Each
// field is optional, and a count is the total since the file opened.
namespace statistics_field {
enum : uint16_t {
	bytes_read = 1,    // integer
	video_skipped = 2, // integer, frames the plugin decoded and dropped without giving them to the player
	pixel_format = 3,  // text, the name of the decoded video's pixel format
	gpu_decoding = 4,  // boolean, the graphics card decodes the video
};
}

// An export to a file in one of the encoder's formats. The samples come at the rate and with the
// channels it names, as interleaved 32-bit float.
namespace encode_field {
enum : uint16_t {
	format = 1,      // text, the ID of one of the role's formats
	quality = 2,     // integer, the index of one of the format's qualities
	sample_rate = 3, // integer, in Hz
	channels = 4,    // integer
	speaker = 5,     // integer, a tegu_speaker, once for each channel in order
	path = 6,        // text, UTF-8, the file to write
	tag = 7,         // record of tag_field, once for each tag of the source
	cover = 8,       // record of cover_picture_field, the source's cover art, missing without one
};
}

namespace tag_field {
enum : uint16_t {
	key = 1,   // text, such as "title" or "artist", as FFmpeg's muxers name the tags
	value = 2, // text, UTF-8
};
}

namespace cover_picture_field {
enum : uint16_t {
	picture = 1, // bytes, a PNG or JPEG file
	width = 2,   // integer, in pixels
	height = 3,  // integer
};
}

}

}
