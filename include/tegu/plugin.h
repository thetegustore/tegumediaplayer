#pragma once

// What a plugin DLL for Tegu Media Player is written with. A plugin is a 64-bit DLL in the plugins
// folder next to tegumediaplayer.exe, which names itself with TEGU_DEFINE_PLUGIN and declares each of
// its roles: TEGU_PLAYS_FILES for playing the formats it declares in place of the player's built-in
// FFmpeg player, and TEGU_VISUALIZER for drawing pictures from the audio that plays while a file
// without video plays. A plugin with options for the user declares them with TEGU_DEFINE_SETTINGS.
//
// The player reads a plugin's info from the DLL file without running any of its code, and picks the
// plugin for a file by the info's byte patterns and extensions. It loads each plugin in a process of
// its own and calls the plugin's functions from one thread of that process, so a plugin needs no
// locking. A plugin that crashes or stops responding only ends that process.
//
// This header turns the functions and declarations below into the binary interface of tegu/abi.h
// and tegu/message.h, so a plugin built with it works with players built before and after it.

#include <tegu/abi.h>
#include <tegu/message.h>

#include <array>
#include <cstddef>
#include <cstring>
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

	// Audio, as interleaved 32-bit float samples. No audio when channels is 0.
	int sample_rate;
	int channels;
	uint32_t channel_mask; // speaker positions, as in WAVEFORMATEXTENSIBLE, or 0 for the usual layout
	int audio_track_count; // tracks select_audio_track can choose between

	// Video, in frames of this size and format. No video when width is 0.
	int width;
	int height;
	uint32_t pixel_format; // tegu_pixel_format
	tegu_color color;
	double frame_rate; // frames per second, or 0 when unknown

	// The songs or other parts of the file the user can choose between, such as the songs of a game's
	// soundtrack in one file. Each opens on its own, as host::sub_track() says. 0 or 1 for a file of
	// one.
	int sub_track_count;
} tegu_media;

namespace tegu {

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

	// The name of an audio track, from 0, and its language, such as "jpn"
	void audio_track(int index, std::string_view name, std::string_view language = {}) const {
		message_writer m(msg::audio_track);
		m.add_int(msg::audio_track_field::index, index);
		m.add_text(msg::audio_track_field::name, name);
		if (!language.empty())
			m.add_text(msg::audio_track_field::language, language);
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
} tegu_plugin;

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
constexpr std::vector<uint8_t> encode_plays_files(const char* extensions, int priority, const std::array<pattern, Count>& patterns) {
	namespace f = tegu::msg::role_field;
	tegu::message_writer m(tegu::msg::role);
	m.add_int(f::kind, tegu::msg::plays_files);
	split(extensions, '|', [&](std::string_view extension) { m.add_text(f::extension, extension); });
	m.add_int(f::priority, priority);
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
inline settings_binding* settings = nullptr;
inline tegu_post_function post = nullptr;

struct open_state {
	tegu::host host;
	void* state = nullptr;
	bool visualizer = false;
};
inline std::vector<open_state*> open_states;

struct plugin_registration {
	explicit plugin_registration(const tegu_plugin* (*getter)()) { plugin_getter = getter; }
};

struct visualizer_registration {
	explicit visualizer_registration(const tegu_visualizer* (*getter)()) { visualizer_getter = getter; }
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
		reply.add_int(mf::channel_mask, media.channel_mask);
		reply.add_int(mf::audio_track_count, media.audio_track_count);
	}
	if (media.width > 0) {
		reply.add_int(mf::width, media.width);
		reply.add_int(mf::height, media.height);
		reply.add_int(mf::pixel_format, media.pixel_format);
		reply.add_int(mf::color_primaries, media.color.primaries);
		reply.add_int(mf::color_transfer, media.color.transfer);
		reply.add_int(mf::color_matrix, media.color.matrix);
		reply.add_bool(mf::full_range, media.color.full_range != 0);
		if (media.frame_rate > 0)
			reply.add_number(mf::frame_rate, media.frame_rate);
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
	auto* s = new open_state{tegu::host(handle, post, 0, m->fields.get_pointer(tegu::msg::visualize_field::d3d11_device), settings_values()), nullptr, true};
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
			if (s->visualizer && visualizer_getter()->settings_changed)
				visualizer_getter()->settings_changed(s->state);
			else if (!s->visualizer && plugin_getter()->settings_changed)
				plugin_getter()->settings_changed(s->state);
		}
		return;
	}

	auto* s = static_cast<open_state*>(state);
	const tegu_plugin* plugin = s->visualizer ? nullptr : plugin_getter();
	if (m->type == tegu::msg::repeat && plugin && plugin->set_repeat)
		plugin->set_repeat(s->state, m->fields.get_bool(tegu::msg::repeat_field::on).value_or(false) ? 1 : 0);
	if (m->type == tegu::msg::select_audio_track && plugin && plugin->select_audio_track)
		plugin->select_audio_track(s->state, int(m->fields.get_int(tegu::msg::select_audio_track_field::index).value_or(0)));
}

inline std::vector<uint8_t> hello_reply;

inline const uint8_t* load(const uint8_t* hello, uint32_t size, uint32_t* reply_size) {
	namespace f = tegu::msg::plugin_hello_field;
	std::optional<tegu::message_reader> m = tegu::message_reader::parse({hello, size});
	post = m ? reinterpret_cast<tegu_post_function>(m->fields.get_pointer(tegu::msg::hello_field::post)) : nullptr;

	tegu::message_writer reply(tegu::msg::plugin_hello);
	const tegu_plugin* plugin = plugin_getter ? plugin_getter() : nullptr;
	const tegu_visualizer* visualizer = visualizer_getter ? visualizer_getter() : nullptr;
	if (post && settings)
		reply.add_int(f::handles, tegu::msg::settings);
	if (post && plugin) {
		reply.add_int(f::handles, tegu::msg::open);
		if (plugin->set_repeat)
			reply.add_int(f::handles, tegu::msg::repeat);
		if (plugin->select_audio_track)
			reply.add_int(f::handles, tegu::msg::select_audio_track);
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

// Each declaration puts a message in the info section, which the linker keeps because it is exported
#define TEGUDETAIL_INFO(variable, ...) \
	__pragma(section(TEGU_INFO_SECTION, read)) \
	struct variable##_encoder { \
		static constexpr std::vector<uint8_t> encode() { return __VA_ARGS__; } \
	}; \
	extern "C" __declspec(dllexport) __declspec(allocate(TEGU_INFO_SECTION)) alignas(tegu_info_alignment) const auto variable = tegudetail::to_array<variable##_encoder>();

// Names the plugin, once in each DLL. What the plugin does comes in its role declarations below.
#define TEGU_DEFINE_PLUGIN(display_name, version_text) TEGUDETAIL_INFO(tegu_plugin_info, tegudetail::encode_plugin_info(display_name, version_text))

// The role of a plugin that plays files: its extensions separated by |, such as "mod|xm", its
// priority among plugins for the same file, the function that returns its functions, and any byte
// patterns written with TEGU_PATTERN. A file is the plugin's when one of its patterns matches, or else
// when its extension is one of the plugin's.
#define TEGU_PLAYS_FILES(extension_list, plugin_priority, get_plugin_function, ...) \
	static constexpr auto tegu_pattern_list = tegudetail::pattern_list(__VA_ARGS__); \
	TEGUDETAIL_INFO(tegu_plays_files_role, tegudetail::encode_plays_files(extension_list, plugin_priority, tegu_pattern_list)) \
	static const tegudetail::plugin_registration tegu_plugin_registration(get_plugin_function);

// The role of a visualizer, with the function that returns its functions
#define TEGU_VISUALIZER(get_visualizer_function) \
	TEGUDETAIL_INFO(tegu_visualizer_role, tegudetail::encode_visualizer()) \
	static const tegudetail::visualizer_registration tegu_visualizer_registration(get_visualizer_function);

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
