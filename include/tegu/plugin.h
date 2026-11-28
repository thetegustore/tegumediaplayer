#pragma once

// What a plugin DLL for Tegu Media Player is written with. A plugin is a 64-bit DLL in the plugins
// folder next to tegumediaplayer.exe. A plugin with DLLs of its own goes in a folder of its name
// there, such as plugins\my_plugin\my_plugin.dll, and its DLLs load from beside it. The plugin names
// itself with TEGU_DEFINE_PLUGIN and declares each of its roles with a macro of its own, such as
// TEGU_PLAYS_FILES. A plugin with options for the user declares them with TEGU_DEFINE_SETTINGS.
//
// The player reads a plugin's info from the DLL file without running any of its code, and picks the
// plugin for a file by the info's byte patterns and extensions. It loads each plugin in a process of
// its own and calls the plugin's functions from one thread of that process, so a plugin needs no
// locking. A plugin that crashes or stops responding only ends that process.
//
// This header turns the functions and declarations below into the binary interface of tegu/abi.h
// and tegu/message.h, so a plugin built with it works with players built before and after it.

#include <tegu/abi.h>
#include <tegu/layouts.h>
#include <tegu/message.h>

#include <array>
#include <cstddef>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The colors of video, as the code points of ITU-T H.273. 2 means unspecified, which the player
// takes as BT.709.
typedef struct tegu_color {
	uint8_t primaries;
	uint8_t transfer;
	uint8_t matrix;
	uint8_t full_range; // 1 for full-range YUV, 0 for limited range
} tegu_color;

// What a file holds, which open fills in
typedef struct tegu_media {
	double duration; // seconds, or a negative number when unknown

	// Audio, as interleaved 32-bit float samples. No audio when channels is 0. speakers points at the
	// speaker of each channel in order, such as tegu::layouts::stereo, and the player reads it during
	// open. Without it, 1 channel is mono and 2 are stereo, and more channels fail to open unless
	// ambisonic.order is set.
	int sample_rate;
	int channels;
	const tegu_speaker* speakers;
	tegu_ambisonic ambisonic;
	int audio_track_count; // tracks select_audio_track can choose between

	// Video, in frames of this size and format. No video when width is 0. The format is video_format
	// when its layout is not TEGU_LAYOUT_NONE, and otherwise pixel_format. A plugin whose format is
	// one of the tegu_pixel_format values and that sets video_format also tells the player the
	// pixel_format, so players that don't know video_format play it.
	int width;
	int height;
	uint32_t pixel_format; // tegu_pixel_format
	tegu_video_format video_format;
	tegu_color color;
	double frame_rate;   // frames per second, or 0 when unknown
	int rotation;        // clockwise quarter turns that show the video upright
	double pixel_aspect; // the width of a pixel over its height, or 0 for square pixels

	// The songs or other parts of the file the user can choose between, such as the songs of a game's
	// soundtrack in one file. Each opens on its own, as host::sub_track() says. 0 or 1 for a file of
	// one.
	int sub_track_count;

	// For a plugin that describes the file's streams by their index, as host::info does: the audio
	// track that plays from the open, from 0, and the index of the stream that plays as the video, or
	// -1, which it is before open, when the plugin names no streams
	int audio_track;
	int video_stream;
} tegu_media;

// What the frames of a video carry besides their pixels. A value left at 0 is unspecified or, for
// the mastering display and the content light level, absent.
typedef struct tegu_mastering_display {
	double red[2];   // CIE 1931 x and y of the display's primaries and white point
	double green[2];
	double blue[2];
	double white[2];
	double min_luminance; // nits
	double max_luminance;
} tegu_mastering_display;

typedef struct tegu_frame_info {
	int chroma_location; // 0 for unspecified, else H.273's chroma_sample_loc_type plus 1
	int has_mastering;
	tegu_mastering_display mastering;
	int has_content_light;
	uint32_t max_cll;  // nits of the brightest pixel in the content
	uint32_t max_fall; // nits of the brightest frame's average
} tegu_frame_info;

namespace tegu {

// The formats of tegu_media::video_format
namespace video_formats {

constexpr tegu_video_format planar(uint32_t bit_depth, uint32_t chroma_shift_x, uint32_t chroma_shift_y, uint32_t bit_shift = 0) {
	return {TEGU_LAYOUT_PLANAR, 0, bit_depth, bit_shift, chroma_shift_x, chroma_shift_y};
}

constexpr tegu_video_format semiplanar(uint32_t bit_depth, uint32_t chroma_shift_x, uint32_t chroma_shift_y, uint32_t bit_shift = 0) {
	return {TEGU_LAYOUT_SEMIPLANAR, 0, bit_depth, bit_shift, chroma_shift_x, chroma_shift_y};
}

// In memory
inline constexpr tegu_video_format i420 = planar(8, 1, 1);
inline constexpr tegu_video_format nv12 = semiplanar(8, 1, 1);
inline constexpr tegu_video_format p010 = semiplanar(10, 1, 1, 6);
inline constexpr tegu_video_format p012 = semiplanar(12, 1, 1, 4);
inline constexpr tegu_video_format p016 = semiplanar(16, 1, 1);
inline constexpr tegu_video_format bgra = {TEGU_LAYOUT_BGRA, 0, 8, 0, 0, 0};
inline constexpr tegu_video_format x2bgr10 = {TEGU_LAYOUT_X2BGR10, 0, 10, 0, 0, 0};

// On the GPU
inline constexpr tegu_video_format gpu_bgra = {TEGU_LAYOUT_BGRA, 1, 8, 0, 0, 0};
inline constexpr tegu_video_format gpu_x2bgr10 = {TEGU_LAYOUT_X2BGR10, 1, 10, 0, 0, 0};
inline constexpr tegu_video_format gpu_nv12 = {TEGU_LAYOUT_SEMIPLANAR, 1, 8, 0, 1, 1};
inline constexpr tegu_video_format gpu_p010 = {TEGU_LAYOUT_SEMIPLANAR, 1, 10, 6, 1, 1};

}

// What only the plugin knows of how playback goes, for host::statistics. The player counts the frames
// it gets itself. A value left out is one the plugin doesn't know.
struct playback_counts {
	std::optional<int64_t> bytes_read;
	std::optional<int64_t> video_skipped; // frames decoded and dropped without giving them to the player
	std::string_view pixel_format;        // the name of the decoded video's pixel format, empty when unknown
	std::optional<bool> gpu_decoding;
};

// What the player offers an open file or visualizer, and what the plugin tells the player about it.
// The plugin may tell the player things only while the player is in a call into the plugin, such as
// during open or read_audio, and any time from then on, such as a length it only learns later.
class host {
public:
	host(void* handle, tegu_post_function post, int sub_track, void* d3d11_device, const void* settings)
		: m_handle(handle), m_post(post), m_sub_track(sub_track), m_device(d3d11_device), m_settings(settings) {}

	// The sub-track to open, from 0 to tegu_media::sub_track_count - 1. Always 0 for the first open of
	// a file, which tells the player how many there are.
	int sub_track() const { return m_sub_track; }

	// The ID3D11Device on the graphics card that shows the video. It stays valid until close. For a
	// file, null when the player has no graphics card to show video on, and then the plugin gives its
	// frames in memory or fails to open. When the player moves to another device, such as after the
	// graphics driver restarts, it closes the file or visualizer and opens it again with the new one.
	void* d3d11_device() const { return m_device; }

	// The plugin's settings struct, as TEGU_DEFINE_SETTINGS names it, with the values the user set.
	// The player changes them only between calls into the plugin, and then calls settings_changed.
	// Its strings stay valid until the next change. Null for a plugin without settings.
	const void* settings() const { return m_settings; }

	// Why open fails, in UTF-8. Call it before open returns null.
	void error(std::string_view text) const {
		message_writer m(msg::error);
		m.add_text(msg::error_field::text, text);
		post(m);
	}

	// A labeled value the media information window shows, in UTF-8
	void info(msg::info_group group, std::string_view name, std::string_view value) const {
		message_writer m(msg::info);
		m.add_int(msg::info_field::group, group);
		m.add_text(msg::info_field::name, name);
		m.add_text(msg::info_field::value, value);
		post(m);
	}

	// A tag of the file under the name the media information window shows, with the key the file
	// stores it under, which an export writes, in UTF-8
	void tag(std::string_view name, std::string_view key, std::string_view value) const {
		message_writer m(msg::info);
		m.add_int(msg::info_field::group, msg::tag_group);
		m.add_text(msg::info_field::name, name);
		m.add_text(msg::info_field::value, value);
		m.add_text(msg::info_field::key, key);
		post(m);
	}

	// A labeled value about one stream of the file, from its index in the file. The audio or video group
	// says what kind of stream it is, and the media information window lists each stream apart.
	void info(msg::info_group group, int stream, std::string_view name, std::string_view value) const {
		message_writer m(msg::info);
		m.add_int(msg::info_field::group, group);
		m.add_text(msg::info_field::name, name);
		m.add_text(msg::info_field::value, value);
		m.add_int(msg::info_field::stream, stream);
		post(m);
	}

	// A labeled value about a stream that is neither audio nor video, such as subtitles or cover art,
	// with the name of its kind
	void info(int stream, std::string_view kind, std::string_view name, std::string_view value) const {
		message_writer m(msg::info);
		m.add_int(msg::info_field::group, msg::file_group);
		m.add_text(msg::info_field::name, name);
		m.add_text(msg::info_field::value, value);
		m.add_int(msg::info_field::stream, stream);
		m.add_text(msg::info_field::kind, kind);
		post(m);
	}

	// The counts of how playback goes, which the statistics and codec tabs show. The plugin may post
	// them again as they grow.
	void statistics(const playback_counts& counts) const {
		namespace f = msg::statistics_field;
		message_writer m(msg::statistics);
		if (counts.bytes_read)
			m.add_int(f::bytes_read, *counts.bytes_read);
		if (counts.video_skipped)
			m.add_int(f::video_skipped, *counts.video_skipped);
		if (!counts.pixel_format.empty())
			m.add_text(f::pixel_format, counts.pixel_format);
		if (counts.gpu_decoding)
			m.add_bool(f::gpu_decoding, *counts.gpu_decoding);
		post(m);
	}

	// The cover art of the file, or of one of its sub-tracks, as the bytes of a picture file such as a
	// PNG or JPEG file
	void cover(std::span<const uint8_t> picture) const { cover(picture, -1); }
	void cover(std::span<const uint8_t> picture, int sub_track) const {
		message_writer m(msg::cover);
		m.add_bytes(msg::cover_field::picture, picture);
		if (sub_track >= 0)
			m.add_int(msg::cover_field::sub_track, sub_track);
		post(m);
	}

	void chapter(double start, std::string_view title) const {
		message_writer m(msg::chapter);
		m.add_number(msg::chapter_field::start, start);
		m.add_text(msg::chapter_field::title, title);
		post(m);
	}

	// The name of an audio track, from 0, and its language, such as "jpn". A plugin that describes the
	// file's streams by their index also names the track's stream.
	void audio_track(int index, std::string_view name, std::string_view language = {}, int stream = -1) const {
		message_writer m(msg::audio_track);
		m.add_int(msg::audio_track_field::index, index);
		m.add_text(msg::audio_track_field::name, name);
		if (!language.empty())
			m.add_text(msg::audio_track_field::language, language);
		if (stream >= 0)
			m.add_int(msg::audio_track_field::stream, stream);
		post(m);
	}

	// The name of a sub-track, from 0, with details the media information window shows beside it,
	// such as its length, and its artist where it has one of its own. The player numbers the
	// sub-tracks the plugin names none for.
	void describe_sub_track(int index, std::string_view name, std::string_view details = {}, std::string_view artist = {}) const {
		message_writer m(msg::sub_track);
		m.add_int(msg::sub_track_field::index, index);
		m.add_text(msg::sub_track_field::name, name);
		if (!details.empty())
			m.add_text(msg::sub_track_field::details, details);
		if (!artist.empty())
			m.add_text(msg::sub_track_field::artist, artist);
		post(m);
	}

	// The length of the media in seconds, once it is known or when it changes
	void duration(double seconds) const {
		message_writer m(msg::duration);
		m.add_number(msg::duration_field::seconds, seconds);
		post(m);
	}

	// What the video frames carry, from the frame read_video returns and on. Call it during read_video
	// when a value changes. It replaces the values from before.
	void frame_info(const tegu_frame_info& info) const {
		namespace f = msg::frame_info_field;
		message_writer m(msg::frame_info);
		if (info.chroma_location > 0)
			m.add_int(f::chroma_location, info.chroma_location);
		if (info.has_mastering) {
			namespace d = msg::mastering_field;
			const tegu_mastering_display& s = info.mastering;
			m.begin_record(f::mastering);
			m.add_number(d::red_x, s.red[0]);
			m.add_number(d::red_y, s.red[1]);
			m.add_number(d::green_x, s.green[0]);
			m.add_number(d::green_y, s.green[1]);
			m.add_number(d::blue_x, s.blue[0]);
			m.add_number(d::blue_y, s.blue[1]);
			m.add_number(d::white_x, s.white[0]);
			m.add_number(d::white_y, s.white[1]);
			m.add_number(d::min_luminance, s.min_luminance);
			m.add_number(d::max_luminance, s.max_luminance);
			m.end_record();
		}
		if (info.has_content_light) {
			m.begin_record(f::content_light);
			m.add_int(msg::content_light_field::max_cll, info.max_cll);
			m.add_int(msg::content_light_field::max_fall, info.max_fall);
			m.end_record();
		}
		post(m);
	}

	// A message this class has no function for
	void post(message_writer& message) const {
		const std::vector<uint8_t>& bytes = message.bytes();
		m_post(m_handle, bytes.data(), uint32_t(bytes.size()));
	}

private:
	void* m_handle;
	tegu_post_function m_post;
	int m_sub_track;
	void* m_device;
	const void* m_settings;
};

}

// A plugin that plays files. open and close are needed, and the others may be null.
typedef struct tegu_plugin {
	// Opens the file at the UTF-8 path and fills in what it holds. Returns the plugin's state for the
	// file, or null after host->error. The host stays valid until close.
	void* (*open)(const tegu::host* host, const char* path, tegu_media* media);
	void (*close)(void* file);

	// The next audio block or video frame. Returns TEGU_RESULT_OK with it filled in, TEGU_RESULT_END
	// at the end of the stream, or TEGU_RESULT_ERROR. A frame on the GPU is drawn into its texture
	// with the immediate context of host->d3d11_device() before read_video returns.
	int (*read_audio)(void* file, tegu_audio_block* block);
	int (*read_video)(void* file, tegu_video_frame* frame);

	// Moves both streams to the time, in seconds from the start of the media, or to a moment before
	// it. The player skips what comes before the time. Returns TEGU_RESULT_OK or TEGU_RESULT_ERROR.
	int (*seek)(void* file, double seconds);

	// Switches the audio to another track, from 0 to tegu_media::audio_track_count - 1. Null for a
	// plugin whose files have one track at most.
	int (*select_audio_track)(void* file, int index);

	// Turns repeat on or off, which the player calls after open and whenever the user changes it.
	// While repeat is on, the plugin plays on from the file's loop point at its loop start itself,
	// without a gap, such as a song's loop with its notes still sounding, and never ends its streams.
	// The times of what follows go back to the loop start. Null for a plugin that leaves repeat to
	// the player, which seeks to the start at the end, with a gap.
	int (*set_repeat)(void* file, int repeat);

	// The user changed the plugin's settings while the file is open, and host->settings() holds the
	// new values. Null for a plugin that reads the settings struct as it plays, or that takes a change
	// from the next file on.
	void (*settings_changed)(void* file);

	// Tells how the next seek lands, which the player calls before each seek. A fast seek lands on a
	// keyframe or the nearest cheap point, as a scrub needs, and an exact seek decodes up to the time.
	// Null for a plugin that always lands the same way, and the player then skips what comes before
	// the time itself.
	void (*set_seek_mode)(void* file, int fast);
} tegu_plugin;

// A tag of the audio an export comes from, in UTF-8, with the names FFmpeg's muxers know, such as
// "title" and "artist"
typedef struct tegu_tag {
	const char* key;
	const char* value;
} tegu_tag;

// What to export, which the encoder's open function gets. The pointers stay valid until open returns.
typedef struct tegu_export {
	const char* format; // the ID of one of the role's formats
	int quality;        // the index of one of the format's qualities
	int sample_rate;    // of the samples encode gets, one the format takes
	int channels;       // of the samples, no more than the format takes
	const tegu_speaker* speakers; // of each channel
	const char* path;   // UTF-8, the file to write, which the player removes after a failed or canceled export

	const tegu_tag* tags;
	int tag_count;

	// The cover art, as the bytes of a PNG or JPEG file, or null without one
	const uint8_t* cover;
	uint32_t cover_size;
	int cover_width;
	int cover_height;
} tegu_export;

// An encoder. open, encode and close are needed.
typedef struct tegu_encoder {
	// Opens the file and prepares to encode. Returns the encoder's state, or null after host->error.
	// The host stays valid until close.
	void* (*open)(const tegu::host* host, const tegu_export* request);

	// Encodes interleaved samples, as many frames as given. With no frames, the audio has ended, and
	// the encoder writes what it holds and finishes the file. Returns TEGU_RESULT_OK, or
	// TEGU_RESULT_ERROR after host->error.
	int (*encode)(void* encoder, const float* samples, uint32_t frames);

	// Closes the file, finished or not
	void (*close)(void* encoder);
} tegu_encoder;

namespace tegu {

// A quality an encoder's format offers
struct encoder_quality {
	msg::quality_kind kind;
	int value;
};

// A file format an encoder writes, which the export window offers
struct encoder_format {
	const char* id;        // the same in every version of the plugin, such as "flac"
	const char* name;      // as the export window shows it, such as "FLAC"
	const char* extension; // of the files, without the dot
	std::span<const encoder_quality> qualities;
	int default_quality = 0;
	std::span<const int> sample_rates; // the rates in Hz the format takes, or empty for any
	int max_channels = 8;
	bool holds_tags = false;
	bool holds_cover = false;
};

}

// A visualizer. open, close and render are needed.
typedef struct tegu_visualizer {
	// Prepares to draw with host->d3d11_device(). Returns the visualizer's state, or null after
	// host->error. The host stays valid until close.
	void* (*open)(const tegu::host* host);
	void (*close)(void* visualizer);

	// Draws the frame into its texture before it returns. Returns TEGU_RESULT_OK, or TEGU_RESULT_ERROR
	// when the visualizer can't draw any more, which closes it.
	int (*render)(void* visualizer, const tegu_visualizer_frame* frame);

	// The user changed the visualizer's settings while it is open, as for tegu_plugin
	void (*settings_changed)(void* visualizer);
} tegu_visualizer;

namespace tegudetail {

// The info sections, encoded while the plugin compiles

struct pattern {
	uint32_t file_offset;
	const char* bytes;
	uint32_t size;
};

template <typename... Patterns>
constexpr std::array<pattern, sizeof...(Patterns)> pattern_list(Patterns... patterns) {
	return {patterns...};
}

// The tegu_pixel_format that names the format, or 0 for a format that has none
constexpr uint32_t legacy_pixel_format(const tegu_video_format& v) {
	if (v.gpu) {
		if (v.layout == TEGU_LAYOUT_BGRA)
			return TEGU_PIXELS_GPU_BGRA;
		return v.layout == TEGU_LAYOUT_X2BGR10 ? TEGU_PIXELS_GPU_RGB10 : 0;
	}
	if (v.layout == TEGU_LAYOUT_BGRA)
		return TEGU_PIXELS_BGRA;
	bool i420 = v.layout == TEGU_LAYOUT_PLANAR && v.bit_depth == 8 && v.bit_shift == 0 && v.chroma_shift_x == 1 && v.chroma_shift_y == 1;
	return i420 ? TEGU_PIXELS_I420 : 0;
}

// Calls add with each part of the text between the separators
template <typename Add>
constexpr void split(std::string_view text, char separator, Add&& add) {
	for (size_t start = 0; start <= text.size();) {
		size_t end = text.find(separator, start);
		if (end == std::string_view::npos)
			end = text.size();
		if (end > start)
			add(text.substr(start, end - start));
		start = end + 1;
	}
}

constexpr std::vector<uint8_t> encode_plugin_info(const char* name, const char* version) {
	tegu::message_writer m(tegu::msg::plugin_info);
	m.add_text(tegu::msg::plugin_info_field::name, name);
	m.add_text(tegu::msg::plugin_info_field::version, version);
	return m.bytes();
}

template <size_t Count>
constexpr std::vector<uint8_t> encode_plays_files(const char* extensions, int priority, const std::array<pattern, Count>& patterns, bool fallback = false) {
	namespace f = tegu::msg::role_field;
	tegu::message_writer m(tegu::msg::role);
	m.add_int(f::kind, tegu::msg::plays_files);
	split(extensions, '|', [&](std::string_view extension) { m.add_text(f::extension, extension); });
	m.add_int(f::priority, priority);
	if (fallback)
		m.add_bool(f::fallback, true);
	for (const pattern& p : patterns) {
		m.begin_record(f::pattern);
		m.add_int(tegu::msg::pattern_field::offset, p.file_offset);
		std::vector<uint8_t> bytes;
		for (uint32_t i = 0; i < p.size; i++)
			bytes.push_back(uint8_t(p.bytes[i]));
		m.add_bytes(tegu::msg::pattern_field::bytes, bytes);
		m.end_record();
	}
	return m.bytes();
}

constexpr std::vector<uint8_t> encode_visualizer() {
	tegu::message_writer m(tegu::msg::role);
	m.add_int(tegu::msg::role_field::kind, tegu::msg::visualizer);
	return m.bytes();
}

constexpr std::vector<uint8_t> encode_encodes(std::span<const tegu::encoder_format> formats) {
	namespace f = tegu::msg::encoder_format_field;
	tegu::message_writer m(tegu::msg::role);
	m.add_int(tegu::msg::role_field::kind, tegu::msg::encodes);
	for (const tegu::encoder_format& format : formats) {
		m.begin_record(tegu::msg::role_field::format);
		m.add_text(f::id, format.id);
		m.add_text(f::name, format.name);
		m.add_text(f::extension, format.extension);
		for (const tegu::encoder_quality& quality : format.qualities) {
			m.begin_record(f::quality);
			m.add_int(tegu::msg::quality_field::kind, quality.kind);
			m.add_int(tegu::msg::quality_field::value, quality.value);
			m.end_record();
		}
		m.add_int(f::default_quality, format.default_quality);
		for (int rate : format.sample_rates)
			m.add_int(f::sample_rate, rate);
		m.add_int(f::max_channels, format.max_channels);
		m.add_bool(f::holds_tags, format.holds_tags);
		m.add_bool(f::holds_cover, format.holds_cover);
		m.end_record();
	}
	return m.bytes();
}

struct setting {
	const char* id;
	const char* label;
	tegu::msg::setting_kind kind;
	uint32_t offset; // of the member in the plugin's settings struct
	float minimum;
	float maximum;
	float step;
	float default_value; // for a toggle, a number or a choice
	const char* text;    // a choice's names separated by |, a file's filter as name|patterns, or a text's default
	const char* help = nullptr;
};

constexpr setting with_help(setting s, const char* help) {
	s.help = help;
	return s;
}

constexpr bool has_value(tegu::msg::setting_kind kind) {
	return kind <= tegu::msg::folder;
}

constexpr tegu::value_type value_type_of(tegu::msg::setting_kind kind) {
	switch (kind) {
	case tegu::msg::toggle:
		return tegu::value_type::boolean;
	case tegu::msg::number:
		return tegu::value_type::number;
	case tegu::msg::choice:
		return tegu::value_type::integer;
	default:
		return tegu::value_type::text;
	}
}

template <size_t Count>
constexpr std::vector<uint8_t> encode_settings_info(const std::array<setting, Count>& settings) {
	namespace f = tegu::msg::setting_field;
	tegu::message_writer m(tegu::msg::settings_info);
	for (const setting& s : settings) {
		m.begin_record(tegu::msg::settings_info_field::setting);
		m.add_text(f::label, s.label);
		m.add_int(f::kind, s.kind);
		if (has_value(s.kind)) {
			m.add_text(f::id, s.id);
			m.add_int(f::value_type, int64_t(value_type_of(s.kind)));
			if (s.help && *s.help)
				m.add_text(f::help, s.help);
		}
		switch (s.kind) {
		case tegu::msg::toggle:
			m.add_bool(f::default_value, s.default_value != 0);
			break;
		case tegu::msg::number:
			m.add_number(f::minimum, s.minimum);
			m.add_number(f::maximum, s.maximum);
			m.add_number(f::step, s.step);
			m.add_number(f::default_value, s.default_value);
			break;
		case tegu::msg::choice:
			m.add_int(f::default_value, int64_t(s.default_value));
			split(s.text, '|', [&](std::string_view name) { m.add_text(f::choice, name); });
			break;
		case tegu::msg::text:
			m.add_text(f::default_value, s.text);
			break;
		case tegu::msg::file: {
			std::string_view filter = s.text;
			size_t bar = filter.find('|');
			if (bar != std::string_view::npos) {
				m.add_text(f::filter_name, filter.substr(0, bar));
				m.add_text(f::filter_patterns, filter.substr(bar + 1));
			}
			m.add_text(f::default_value, "");
			break;
		}
		case tegu::msg::folder:
			m.add_text(f::default_value, "");
			break;
		default:
			break;
		}
		m.end_record();
	}
	return m.bytes();
}

// The bytes the encoder's encode() makes, padded with zeros to the info section's alignment, in an
// array that the section can hold
template <typename Encoder>
consteval auto to_array() {
	constexpr size_t size = (Encoder::encode().size() + tegu_info_alignment - 1) / tegu_info_alignment * tegu_info_alignment;
	std::array<uint8_t, size> result = {};
	std::vector<uint8_t> bytes = Encoder::encode();
	for (size_t i = 0; i < bytes.size(); i++)
		result[i] = bytes[i];
	return result;
}

// Rejects a member of the wrong type at compile time
template <typename Member, typename Settings>
constexpr uint32_t member_offset(Member Settings::*, size_t offset) {
	return static_cast<uint32_t>(offset);
}

template <typename... Settings>
constexpr std::array<setting, sizeof...(Settings)> setting_list(Settings... settings) {
	return {settings...};
}

// The plugin's settings struct, which the settings message fills in
struct settings_binding {
	void* values = nullptr;
	std::span<const setting> settings;
	std::vector<std::string> strings; // what the struct's string members point at

	template <typename Value>
	void store(const setting& s, Value value) {
		std::memcpy(static_cast<std::byte*>(values) + s.offset, &value, sizeof(value));
	}

	void store_text(size_t index, std::string_view text) {
		strings[index] = text;
		store(settings[index], strings[index].c_str());
	}

	void apply_defaults() {
		strings.resize(settings.size());
		for (size_t i = 0; i < settings.size(); i++) {
			const setting& s = settings[i];
			switch (s.kind) {
			case tegu::msg::toggle:
				store(s, s.default_value != 0);
				break;
			case tegu::msg::number:
				store(s, s.default_value);
				break;
			case tegu::msg::choice:
				store(s, int(s.default_value));
				break;
			case tegu::msg::text:
				store_text(i, s.text);
				break;
			case tegu::msg::file:
			case tegu::msg::folder:
				store_text(i, "");
				break;
			default:
				break;
			}
		}
	}

	// A value of another type than the setting's leaves the setting as it was
	void apply(const tegu::record_reader& message) {
		message.each(tegu::msg::settings_field::value, tegu::value_type::record, [&](const tegu::field_view& field) {
			std::optional<tegu::record_reader> value = tegu::record_reader::parse(field.value);
			std::optional<std::string_view> id = value ? value->get_text(tegu::msg::setting_value_field::id) : std::nullopt;
			for (size_t i = 0; id && i < settings.size(); i++) {
				const setting& s = settings[i];
				if (!has_value(s.kind) || *id != s.id)
					continue;
				uint16_t v = tegu::msg::setting_value_field::value;
				if (s.kind == tegu::msg::toggle) {
					if (std::optional<bool> b = value->get_bool(v))
						store(s, *b);
				} else if (s.kind == tegu::msg::number) {
					if (std::optional<double> n = value->get_number(v))
						store(s, float(*n));
				} else if (s.kind == tegu::msg::choice) {
					if (std::optional<int64_t> c = value->get_int(v))
						store(s, int(*c));
				} else if (std::optional<std::string_view> t = value->get_text(v)) {
					store_text(i, *t);
				}
			}
		});
	}
};

// What the macros register, and the state of the plugin's open files and visualizers
inline const tegu_plugin* (*plugin_getter)() = nullptr;
inline const tegu_visualizer* (*visualizer_getter)() = nullptr;
inline const tegu_encoder* (*encoder_getter)() = nullptr;
inline settings_binding* settings = nullptr;
inline tegu_post_function post = nullptr;

struct open_state {
	enum class kind { file, visualizer, encoder };

	tegu::host host;
	void* state = nullptr;
	kind what = kind::file;
};
inline std::vector<open_state*> open_states;

struct plugin_registration {
	explicit plugin_registration(const tegu_plugin* (*getter)()) { plugin_getter = getter; }
};

struct visualizer_registration {
	explicit visualizer_registration(const tegu_visualizer* (*getter)()) { visualizer_getter = getter; }
};

struct encoder_registration {
	explicit encoder_registration(const tegu_encoder* (*getter)()) { encoder_getter = getter; }
};

struct settings_registration {
	settings_registration(settings_binding& binding, void* values, std::span<const setting> list) {
		binding.values = values;
		binding.settings = list;
		binding.apply_defaults();
		settings = &binding;
	}
};

inline const void* settings_values() {
	return settings ? settings->values : nullptr;
}

inline void forget(open_state* s) {
	std::erase(open_states, s);
	delete s;
}

// The functions the player calls, which call the plugin's own

inline void* open_file(void* handle, const uint8_t* request, uint32_t size) {
	namespace f = tegu::msg::open_field;
	std::optional<tegu::message_reader> m = tegu::message_reader::parse({request, size});
	if (!m || m->type != tegu::msg::open)
		return nullptr;
	std::string path(m->fields.get_text(f::path).value_or(""));
	int sub_track = int(m->fields.get_int(f::sub_track).value_or(0));
	auto* s = new open_state{tegu::host(handle, post, sub_track, m->fields.get_pointer(f::d3d11_device), settings_values())};
	tegu_media media = {};
	media.duration = -1;
	media.video_stream = -1;
	s->state = plugin_getter()->open(&s->host, path.c_str(), &media);
	if (!s->state) {
		delete s;
		return nullptr;
	}

	namespace mf = tegu::msg::media_field;
	tegu::message_writer reply(tegu::msg::media);
	if (media.duration >= 0)
		reply.add_number(mf::duration, media.duration);
	if (media.channels > 0) {
		reply.add_int(mf::sample_rate, media.sample_rate);
		reply.add_int(mf::channels, media.channels);
		if (media.ambisonic.order > 0) {
			namespace af = tegu::msg::ambisonic_field;
			reply.begin_record(mf::ambisonic);
			reply.add_int(af::order, media.ambisonic.order);
			reply.add_int(af::ordering, media.ambisonic.ordering);
			reply.add_int(af::normalization, media.ambisonic.normalization);
			if (media.ambisonic.extra_stereo)
				reply.add_bool(af::extra_stereo, true);
			reply.end_record();
		} else if (media.speakers) {
			for (int i = 0; i < media.channels; i++)
				reply.add_int(mf::speaker, media.speakers[i]);
			if (uint32_t mask = tegu::layouts::channel_mask({media.speakers, size_t(media.channels)}))
				reply.add_int(mf::channel_mask, mask);
		}
		reply.add_int(mf::audio_track_count, media.audio_track_count);
		if (media.audio_track > 0)
			reply.add_int(mf::audio_track, media.audio_track);
	}
	if (media.width > 0) {
		reply.add_int(mf::width, media.width);
		reply.add_int(mf::height, media.height);
		if (media.video_format.layout != TEGU_LAYOUT_NONE) {
			const tegu_video_format& v = media.video_format;
			reply.begin_record(mf::video_format);
			reply.add_int(tegu::msg::video_format_field::layout, v.layout);
			reply.add_bool(tegu::msg::video_format_field::gpu, v.gpu != 0);
			reply.add_int(tegu::msg::video_format_field::bit_depth, v.bit_depth);
			reply.add_int(tegu::msg::video_format_field::bit_shift, v.bit_shift);
			reply.add_int(tegu::msg::video_format_field::chroma_shift_x, v.chroma_shift_x);
			reply.add_int(tegu::msg::video_format_field::chroma_shift_y, v.chroma_shift_y);
			reply.end_record();
			if (uint32_t legacy = legacy_pixel_format(v))
				reply.add_int(mf::pixel_format, legacy);
		} else {
			reply.add_int(mf::pixel_format, media.pixel_format);
		}
		if (media.rotation & 3)
			reply.add_int(mf::rotation, media.rotation & 3);
		reply.add_int(mf::color_primaries, media.color.primaries);
		reply.add_int(mf::color_transfer, media.color.transfer);
		reply.add_int(mf::color_matrix, media.color.matrix);
		reply.add_bool(mf::full_range, media.color.full_range != 0);
		if (media.frame_rate > 0)
			reply.add_number(mf::frame_rate, media.frame_rate);
		if (media.pixel_aspect > 0 && media.pixel_aspect != 1)
			reply.add_number(mf::pixel_aspect_ratio, media.pixel_aspect);
		if (media.video_stream >= 0)
			reply.add_int(mf::video_stream, media.video_stream);
	}
	if (media.sub_track_count > 1)
		reply.add_int(mf::sub_track_count, media.sub_track_count);
	s->host.post(reply);
	open_states.push_back(s);
	return s;
}

inline void close_file(void* state) {
	auto* s = static_cast<open_state*>(state);
	plugin_getter()->close(s->state);
	forget(s);
}

inline int read_audio(void* state, tegu_audio_block* block) {
	auto* s = static_cast<open_state*>(state);
	return plugin_getter()->read_audio ? plugin_getter()->read_audio(s->state, block) : TEGU_RESULT_END;
}

inline int read_video(void* state, tegu_video_frame* frame) {
	auto* s = static_cast<open_state*>(state);
	return plugin_getter()->read_video ? plugin_getter()->read_video(s->state, frame) : TEGU_RESULT_END;
}

inline int seek(void* state, double seconds) {
	auto* s = static_cast<open_state*>(state);
	return plugin_getter()->seek ? plugin_getter()->seek(s->state, seconds) : TEGU_RESULT_ERROR;
}

inline void* open_visualizer(void* handle, const uint8_t* request, uint32_t size) {
	std::optional<tegu::message_reader> m = tegu::message_reader::parse({request, size});
	if (!m || m->type != tegu::msg::visualize)
		return nullptr;
	auto* s = new open_state{tegu::host(handle, post, 0, m->fields.get_pointer(tegu::msg::visualize_field::d3d11_device), settings_values()), nullptr, open_state::kind::visualizer};
	s->state = visualizer_getter()->open(&s->host);
	if (!s->state) {
		delete s;
		return nullptr;
	}
	open_states.push_back(s);
	return s;
}

inline void close_visualizer(void* state) {
	auto* s = static_cast<open_state*>(state);
	visualizer_getter()->close(s->state);
	forget(s);
}

inline int render(void* state, const tegu_visualizer_frame* frame) {
	return visualizer_getter()->render(static_cast<open_state*>(state)->state, frame);
}

inline void* open_encoder(void* handle, const uint8_t* request, uint32_t size) {
	namespace f = tegu::msg::encode_field;
	std::optional<tegu::message_reader> m = tegu::message_reader::parse({request, size});
	if (!m || m->type != tegu::msg::encode)
		return nullptr;
	const tegu::record_reader& fields = m->fields;

	// What the request holds, kept while open reads it
	std::string format(fields.get_text(f::format).value_or(""));
	std::string path(fields.get_text(f::path).value_or(""));
	std::vector<tegu_speaker> speakers;
	fields.each(f::speaker, tegu::value_type::integer, [&](const tegu::field_view& field) { speakers.push_back(tegu_speaker(tegu::record_reader::int_of(field).value_or(TEGU_SPEAKER_UNKNOWN))); });
	std::vector<std::pair<std::string, std::string>> tag_text;
	fields.each(f::tag, tegu::value_type::record, [&](const tegu::field_view& field) {
		if (std::optional<tegu::record_reader> tag = tegu::record_reader::parse(field.value))
			tag_text.emplace_back(tag->get_text(tegu::msg::tag_field::key).value_or(""), tag->get_text(tegu::msg::tag_field::value).value_or(""));
	});
	std::vector<tegu_tag> tags;
	for (const auto& [key, value] : tag_text)
		tags.push_back({key.c_str(), value.c_str()});

	tegu_export e = {};
	e.format = format.c_str();
	e.quality = int(fields.get_int(f::quality).value_or(0));
	e.sample_rate = int(fields.get_int(f::sample_rate).value_or(0));
	e.channels = int(fields.get_int(f::channels).value_or(0));
	e.speakers = speakers.size() == size_t(e.channels) ? speakers.data() : nullptr;
	e.path = path.c_str();
	e.tags = tags.data();
	e.tag_count = int(tags.size());
	if (std::optional<tegu::record_reader> cover = fields.get_record(f::cover)) {
		if (std::optional<std::span<const uint8_t>> picture = cover->get_bytes(tegu::msg::cover_picture_field::picture)) {
			e.cover = picture->data();
			e.cover_size = uint32_t(picture->size());
			e.cover_width = int(cover->get_int(tegu::msg::cover_picture_field::width).value_or(0));
			e.cover_height = int(cover->get_int(tegu::msg::cover_picture_field::height).value_or(0));
		}
	}

	auto* s = new open_state{tegu::host(handle, post, 0, nullptr, settings_values()), nullptr, open_state::kind::encoder};
	s->state = encoder_getter()->open(&s->host, &e);
	if (!s->state) {
		delete s;
		return nullptr;
	}
	open_states.push_back(s);
	return s;
}

inline int encode(void* state, const float* samples, uint32_t frames) {
	return encoder_getter()->encode(static_cast<open_state*>(state)->state, samples, frames);
}

inline void close_encoder(void* state) {
	auto* s = static_cast<open_state*>(state);
	encoder_getter()->close(s->state);
	forget(s);
}

inline void message(void* state, const uint8_t* bytes, uint32_t size) {
	std::optional<tegu::message_reader> m = tegu::message_reader::parse({bytes, size});
	if (!m)
		return;

	// Settings belong to the plugin as a whole, and each open file and visualizer hears of a change
	if (!state) {
		if (m->type != tegu::msg::settings || !settings)
			return;
		settings->apply(m->fields);
		for (open_state* s : open_states) {
			if (s->what == open_state::kind::visualizer && visualizer_getter()->settings_changed)
				visualizer_getter()->settings_changed(s->state);
			else if (s->what == open_state::kind::file && plugin_getter()->settings_changed)
				plugin_getter()->settings_changed(s->state);
		}
		return;
	}

	auto* s = static_cast<open_state*>(state);
	const tegu_plugin* plugin = s->what == open_state::kind::file ? plugin_getter() : nullptr;
	if (m->type == tegu::msg::repeat && plugin && plugin->set_repeat)
		plugin->set_repeat(s->state, m->fields.get_bool(tegu::msg::repeat_field::on).value_or(false) ? 1 : 0);
	if (m->type == tegu::msg::select_audio_track && plugin && plugin->select_audio_track)
		plugin->select_audio_track(s->state, int(m->fields.get_int(tegu::msg::select_audio_track_field::index).value_or(0)));
	if (m->type == tegu::msg::seek_mode && plugin && plugin->set_seek_mode)
		plugin->set_seek_mode(s->state, m->fields.get_bool(tegu::msg::seek_mode_field::fast).value_or(false) ? 1 : 0);
}

inline std::vector<uint8_t> hello_reply;

inline const uint8_t* load(const uint8_t* hello, uint32_t size, uint32_t* reply_size) {
	namespace f = tegu::msg::plugin_hello_field;
	std::optional<tegu::message_reader> m = tegu::message_reader::parse({hello, size});
	post = m ? reinterpret_cast<tegu_post_function>(m->fields.get_pointer(tegu::msg::hello_field::post)) : nullptr;

	tegu::message_writer reply(tegu::msg::plugin_hello);
	const tegu_plugin* plugin = plugin_getter ? plugin_getter() : nullptr;
	const tegu_visualizer* visualizer = visualizer_getter ? visualizer_getter() : nullptr;
	const tegu_encoder* encoder = encoder_getter ? encoder_getter() : nullptr;
	if (post && settings)
		reply.add_int(f::handles, tegu::msg::settings);
	if (post && plugin) {
		reply.add_int(f::handles, tegu::msg::open);
		if (plugin->set_repeat)
			reply.add_int(f::handles, tegu::msg::repeat);
		if (plugin->select_audio_track)
			reply.add_int(f::handles, tegu::msg::select_audio_track);
		if (plugin->set_seek_mode)
			reply.add_int(f::handles, tegu::msg::seek_mode);
		reply.add_pointer(f::open, reinterpret_cast<const void*>(&open_file));
		reply.add_pointer(f::close, reinterpret_cast<const void*>(&close_file));
		reply.add_pointer(f::read_audio, reinterpret_cast<const void*>(&read_audio));
		reply.add_pointer(f::read_video, reinterpret_cast<const void*>(&read_video));
		reply.add_pointer(f::seek, reinterpret_cast<const void*>(&seek));
	}
	if (post && visualizer) {
		reply.add_int(f::handles, tegu::msg::visualize);
		reply.add_pointer(f::open_visualizer, reinterpret_cast<const void*>(&open_visualizer));
		reply.add_pointer(f::close_visualizer, reinterpret_cast<const void*>(&close_visualizer));
		reply.add_pointer(f::render, reinterpret_cast<const void*>(&render));
	}
	if (post && encoder) {
		reply.add_int(f::handles, tegu::msg::encode);
		reply.add_pointer(f::open_encoder, reinterpret_cast<const void*>(&open_encoder));
		reply.add_pointer(f::encode, reinterpret_cast<const void*>(&encode));
		reply.add_pointer(f::close_encoder, reinterpret_cast<const void*>(&close_encoder));
	}
	if (post)
		reply.add_pointer(f::message, reinterpret_cast<const void*>(&message));
	hello_reply = reply.bytes();
	*reply_size = uint32_t(hello_reply.size());
	return hello_reply.data();
}

}

extern "C" __declspec(dllexport) inline const uint8_t* tegu_load(const uint8_t* hello, uint32_t size, uint32_t* reply_size) {
	return tegudetail::load(hello, size, reply_size);
}

// Bytes at an offset of the file, written as a string literal, such as TEGU_PATTERN(1080, "M.K."). The
// literal's closing null isn't part of the pattern.
#define TEGU_PATTERN(file_offset, literal) tegudetail::pattern{file_offset, literal, static_cast<uint32_t>(sizeof(literal) - 1)}

// The player reads the info section as one block. AddressSanitizer would put a guard after each
// message, which a read of the block then trips over, so the messages stay out of its checks.
#if defined(__SANITIZE_ADDRESS__)
#define TEGUDETAIL_INFO_UNCHECKED __declspec(no_sanitize_address)
#else
#define TEGUDETAIL_INFO_UNCHECKED
#endif

// Each declaration puts a message in the info section, which the linker keeps because it is exported
#define TEGUDETAIL_INFO(variable, ...) \
	__pragma(section(TEGU_INFO_SECTION, read)) \
	struct variable##_encoder { \
		static constexpr std::vector<uint8_t> encode() { return __VA_ARGS__; } \
	}; \
	extern "C" alignas(tegu_info_alignment) __declspec(dllexport) __declspec(allocate(TEGU_INFO_SECTION)) TEGUDETAIL_INFO_UNCHECKED const auto variable = tegudetail::to_array<variable##_encoder>();

// Names the plugin, once in each DLL. What the plugin does comes in its role declarations below.
#define TEGU_DEFINE_PLUGIN(display_name, version_text) TEGUDETAIL_INFO(tegu_plugin_info, tegudetail::encode_plugin_info(display_name, version_text))

#define TEGUDETAIL_PLAYS_FILES(extension_list, plugin_priority, fallback, get_plugin_function, ...) \
	static constexpr auto tegu_pattern_list = tegudetail::pattern_list(__VA_ARGS__); \
	TEGUDETAIL_INFO(tegu_plays_files_role, tegudetail::encode_plays_files(extension_list, plugin_priority, tegu_pattern_list, fallback)) \
	static const tegudetail::plugin_registration tegu_plugin_registration(get_plugin_function);

// The role of a plugin that plays files: its extensions separated by |, such as "mod|xm", its
// priority among plugins for the same file, the function that returns its functions, and any byte
// patterns written with TEGU_PATTERN. A file is the plugin's when one of its patterns matches, or else
// when its extension is one of the plugin's.
#define TEGU_PLAYS_FILES(extension_list, plugin_priority, get_plugin_function, ...) \
	TEGUDETAIL_PLAYS_FILES(extension_list, plugin_priority, false, get_plugin_function, __VA_ARGS__)

// The same role for a plugin that also tries files it doesn't claim, such as a player of many formats.
// The extensions still feed the open dialog and adding a folder's files. A player that predates this
// role treats the plugin as claiming only its extensions and patterns.
#define TEGU_PLAYS_ANY_FILE(extension_list, plugin_priority, get_plugin_function, ...) \
	TEGUDETAIL_PLAYS_FILES(extension_list, plugin_priority, true, get_plugin_function, __VA_ARGS__)

// The role of a visualizer, with the function that returns its functions
#define TEGU_VISUALIZER(get_visualizer_function) \
	TEGUDETAIL_INFO(tegu_visualizer_role, tegudetail::encode_visualizer()) \
	static const tegudetail::visualizer_registration tegu_visualizer_registration(get_visualizer_function);

// The role of an encoder, with the function that returns its functions and a constexpr array or span
// of the tegu::encoder_format values it writes
#define TEGU_ENCODES(get_encoder_function, format_list) \
	TEGUDETAIL_INFO(tegu_encodes_role, tegudetail::encode_encodes(format_list)) \
	static const tegudetail::encoder_registration tegu_encoder_registration(get_encoder_function);

#define TEGUDETAIL_SETTING(member, label, kind, member_type, minimum, maximum, step, default_value, text) \
	tegudetail::setting{#member, label, kind, tegudetail::member_offset<member_type, tegu_settings_type>(&tegu_settings_type::member, offsetof(tegu_settings_type, member)), minimum, maximum, step, default_value, text}

// Each setting names the member of the settings struct that receives its value. The member's name
// also names the value in the player's settings file.
#define TEGU_TOGGLE(member, label, default_value) TEGUDETAIL_SETTING(member, label, tegu::msg::toggle, bool, 0.0f, 1.0f, 1.0f, (default_value) ? 1.0f : 0.0f, "")
#define TEGU_NUMBER(member, label, minimum, maximum, step, default_value) TEGUDETAIL_SETTING(member, label, tegu::msg::number, float, minimum, maximum, step, default_value, "")
#define TEGU_CHOICE(member, label, names, default_index) TEGUDETAIL_SETTING(member, label, tegu::msg::choice, int, 0.0f, 0.0f, 1.0f, static_cast<float>(default_index), names)
#define TEGU_TEXT(member, label, default_text) TEGUDETAIL_SETTING(member, label, tegu::msg::text, const char*, 0.0f, 0.0f, 1.0f, 0.0f, default_text)
#define TEGU_FILE(member, label, filter) TEGUDETAIL_SETTING(member, label, tegu::msg::file, const char*, 0.0f, 0.0f, 1.0f, 0.0f, filter)
#define TEGU_FOLDER(member, label) TEGUDETAIL_SETTING(member, label, tegu::msg::folder, const char*, 0.0f, 0.0f, 1.0f, 0.0f, "")

// A setting with help text, which the options window shows next to it behind a question mark:
// TEGU_HELP(TEGU_TOGGLE(...), "text"). Labels and groups take none.
#define TEGU_HELP(setting_declaration, help_text) tegudetail::with_help(setting_declaration, help_text)

// Text the options window shows between the settings. A group lasts until the next group or
// TEGU_END_GROUP.
#define TEGU_LABEL(text) tegudetail::setting{"", text, tegu::msg::label, 0, 0.0f, 0.0f, 0.0f, 0.0f, ""}
#define TEGU_GROUP(title) tegudetail::setting{"", title, tegu::msg::group, 0, 0.0f, 0.0f, 0.0f, 0.0f, ""}
#define TEGU_END_GROUP() tegudetail::setting{"", "", tegu::msg::group_end, 0, 0.0f, 0.0f, 0.0f, 0.0f, ""}

// Declares the plugin's settings: the struct that host::settings() points at, and its settings
// written with the macros above, in the order the options window shows them. A choice's names are
// separated by |, and a file's filter is its name and its patterns separated by |, such as
// "Samples|*.smp".
#define TEGU_DEFINE_SETTINGS(settings_type, ...) \
	using tegu_settings_type = settings_type; \
	static constexpr auto tegu_setting_list = tegudetail::setting_list(__VA_ARGS__); \
	TEGUDETAIL_INFO(tegu_settings_info, tegudetail::encode_settings_info(tegu_setting_list)) \
	static settings_type tegu_settings_values = {}; \
	static tegudetail::settings_binding tegu_settings_binding; \
	static const tegudetail::settings_registration tegu_settings_registration(tegu_settings_binding, &tegu_settings_values, tegu_setting_list);
