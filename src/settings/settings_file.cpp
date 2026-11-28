#include "settings/settings_file.hpp"

#include "audio/crossover.hpp"
#include "audio/speaker_layout.hpp"
#include "settings/app_data.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

namespace {

using json = nlohmann::json;

// Settings files from before the FFmpeg plugin name the built-in FFmpeg player whose place it took
constexpr char builtin_ffmpeg_id[] = ":ffmpeg";
constexpr char ffmpeg_plugin_id[] = "ffmpeg";

// How the file names each choice
constexpr enum_name<duration_display> duration_names[] = {
	{duration_display::total, "total"},
	{duration_display::remaining, "remaining"},
};
constexpr enum_name<open_action> open_action_names[] = {
	{open_action::replace, "replace"},
	{open_action::add, "add"},
};
constexpr enum_name<color_mode> theme_names[] = {
	{color_mode::system, "system"},
	{color_mode::light, "light"},
	{color_mode::dark, "dark"},
};
constexpr enum_name<wheel_action> wheel_names[] = {
	{wheel_action::volume, "volume"},
	{wheel_action::seek, "seek"},
};
constexpr enum_name<upscale_filter> upscale_names[] = {
	{upscale_filter::catmull_rom, "catmull_rom"},
	{upscale_filter::bilinear, "bilinear"},
	{upscale_filter::nearest, "nearest"},
};

constexpr enum_name<resampler_kind> resampler_names[] = {
	{resampler_kind::sinc, "sinc"},
	{resampler_kind::cubic, "cubic"},
	{resampler_kind::linear, "linear"},
	{resampler_kind::nearest, "nearest"},
};

constexpr enum_name<upmix_mode> upmix_names[] = {
	{upmix_mode::off, "off"},
	{upmix_mode::copy, "copy"},
	{upmix_mode::matrix, "matrix"},
};

constexpr enum_name<crossfeed_level> crossfeed_names[] = {
	{crossfeed_level::off, "off"},
	{crossfeed_level::standard, "default"},
	{crossfeed_level::cmoy, "cmoy"},
	{crossfeed_level::jmeier, "jmeier"},
};

constexpr enum_name<replay_gain_mode> replay_gain_names[] = {
	{replay_gain_mode::off, "off"},
	{replay_gain_mode::track, "track"},
	{replay_gain_mode::album, "album"},
};

void read_in_range(const json* parent, const char* key, int_range range, int& out) {
	read_integer(parent, key, out);
	out = std::clamp(out, range.min, range.max);
}

// Whole decibels in the range
void read_decibels(const json* parent, const char* key, int_range range, double& out) {
	int decibels = int(std::lround(out));
	read_in_range(parent, key, range, decibels);
	out = decibels;
}

// A downmix level, as decibels or "off", from the steps the options offer up to 0 dB
void read_level(const json* parent, const char* key, double& factor) {
	auto it = parent ? parent->find(key) : json::const_iterator();
	if (!parent || it == parent->end())
		return;
	if (it->is_string() && it->get<std::string>() == "off")
		factor = 0;
	else if (it->is_number())
		factor = downmix_factor(std::clamp(it->get<double>(), std::ranges::min(downmix_level_steps), 0.0));
}

// To the half decibel, as the steps the options offer go
json level_value(double factor) {
	return factor > 0 ? json(std::round(downmix_decibels(factor) * 2) / 2) : json("off");
}

// A crossover frequency in Hz, or "off" / 0
void read_crossover(const json* parent, const char* key, int& hz) {
	auto it = parent ? parent->find(key) : json::const_iterator();
	if (!parent || it == parent->end())
		return;
	if (it->is_string() && it->get<std::string>() == "off")
		hz = 0;
	else if (it->is_number_integer()) {
		int value = it->get<int>();
		hz = value > 0 ? std::clamp(value, min_crossover_hz, max_crossover_hz) : 0;
	}
}

json crossover_value(int hz) {
	return hz > 0 ? json(hz) : json("off");
}

}

settings_file::settings_file(std::filesystem::path path) : m_file(std::move(path)) {
}

std::filesystem::path settings_file::default_path() {
	return app_data_file(L"settings.json");
}

settings settings_file::load() {
	const json& document = m_file.load();
	settings v;

	const json* general = find_object(document, "general");
	read_enum(general, "duration", duration_names, v.duration);
	read_bool(general, "remember_window", v.remember_window);
	read_bool(general, "single_instance", v.single_instance);
	read_enum(general, "theme", theme_names, v.theme);
	read_bool(general, "check_for_updates", v.check_for_updates);

	const json* playback = find_object(document, "playback");
	read_in_range(playback, "seek_step", seek_step_range, v.seek_step);
	read_in_range(playback, "seek_step_long", seek_step_range, v.seek_step_long);
	read_enum(playback, "wheel", wheel_names, v.wheel);
	read_bool(playback, "resume", v.resume);
	read_bool(playback, "pause_minimized", v.pause_minimized);

	const json* playlist = find_object(document, "playlist");
	read_enum(playlist, "opening", open_action_names, v.opening);

	const json* video = find_object(document, "video");
	read_enum(video, "upscale", upscale_names, v.video.upscale);
	read_in_range(video, "sdr_white", sdr_white_range, v.video.sdr_white);
	read_bool(video, "hdr", v.video.hdr);
	read_in_range(video, "hdr_brightness", hdr_brightness_range, v.video.hdr_brightness);

	const json* audio = find_object(document, "audio");
	std::string device;
	read_string(audio, "device", device);
	v.audio_device = from_utf8(device);
	read_in_range(audio, "buffer", audio_buffer_range, v.audio_buffer);
	read_in_range(audio, "stream_buffer", stream_buffer_range, v.stream_buffer);
	read_in_range(audio, "volume_step", volume_step_range, v.volume_step);
	read_bool(audio, "remember_volume", v.remember_volume);
	read_bool(audio, "limiter", v.limiter);
	read_bool(audio, "exclusive_mode", v.exclusive_mode);
	read_bool(audio, "spatial_sound", v.spatial_sound);
	read_in_range(audio, "audio_delay", audio_delay_range, v.audio_delay);
	read_enum(audio, "resampler", resampler_names, v.conversion.resampler);
	read_in_range(audio, "filter_length", filter_length_range, v.conversion.zero_crossings);
	read_bool(audio, "keep_pitch", v.conversion.keep_pitch);
	read_level(audio, "center_level", v.conversion.levels.center);
	read_level(audio, "surround_level", v.conversion.levels.surround);
	read_level(audio, "height_level", v.conversion.levels.height);
	read_level(audio, "lfe_level", v.conversion.levels.lfe);
	std::string speaker_layout;
	read_string(audio, "speaker_layout", speaker_layout);
	if (!layout_of_name(speaker_layout).empty())
		v.conversion.speaker_layout = std::move(speaker_layout);
	read_bool(audio, "prevent_clipping", v.conversion.prevent_clipping);
	read_enum(audio, "upmix", upmix_names, v.conversion.upmix);
	read_crossover(audio, "subwoofer_crossover", v.conversion.subwoofer_crossover);
	read_in_range(audio, "balance", balance_range, v.conversion.balance);
	read_bool(audio, "mono", v.conversion.mono);
	read_bool(audio, "headphone_virtualization", v.conversion.headphone_virtualization);
	std::string hrtf_path;
	read_string(audio, "hrtf_path", hrtf_path);
	v.conversion.hrtf_path = from_utf8(hrtf_path);
	read_enum(audio, "crossfeed", crossfeed_names, v.conversion.crossfeed);
	read_enum(audio, "replay_gain", replay_gain_names, v.replay_gain.mode);
	read_decibels(audio, "replay_gain_preamp", replay_gain_range, v.replay_gain.preamp);
	read_decibels(audio, "replay_gain_untagged", replay_gain_range, v.replay_gain.untagged_gain);
	read_bool(audio, "replay_gain_prevent_clipping", v.replay_gain.prevent_clipping);
	read_strings(audio, "languages", v.audio_languages);

	// Remembered handlers map extensions to handler IDs, and entries of other types are left out
	const json* plugins = find_object(document, "plugins");
	read_strings(plugins, "disabled", v.disabled_plugins);
	if (const json* handlers = plugins ? find_object(*plugins, "file_handlers") : nullptr) {
		for (const auto& [extension, handler] : handlers->items()) {
			if (handler.is_string())
				v.file_handlers.push_back({extension, handler.get<std::string>() == builtin_ffmpeg_id ? std::string(ffmpeg_plugin_id) : handler.get<std::string>()});
		}
	}

	// Each plugin's settings, as text by setting ID. The plugin's settings check the values.
	if (const json* by_plugin = plugins ? find_object(*plugins, "settings") : nullptr) {
		for (const auto& [plugin, values] : by_plugin->items()) {
			if (!values.is_object())
				continue;
			plugin_setting_values& read = v.plugin_settings[plugin];
			for (const auto& [id, value] : values.items()) {
				if (value.is_string())
					read[id] = value.get<std::string>();
			}
		}
	}

	// The built-in player's hardware decoding option, until the FFmpeg plugin has a value of its own
	if (auto hardware_decoding = video ? video->find("hardware_decoding") : json::const_iterator(); video && hardware_decoding != video->end() && hardware_decoding->is_boolean())
		v.plugin_settings[ffmpeg_plugin_id].try_emplace("hardware_decoding", hardware_decoding->get<bool>() ? "1" : "0");
	return v;
}

bool settings_file::repeated_file() const {
	bool repeat = false;
	read_bool(find_object(m_file.document(), "playback"), "repeat", repeat);
	return repeat;
}

bool settings_file::save(const settings& v) {
	json document = m_file.document();

	json& general = object_at(document, "general");
	general["duration"] = name_of(duration_names, v.duration);
	for (const char* retired : {"start_volume", "start_volume_percent", "remember_mute"})
		general.erase(retired);
	general["remember_window"] = v.remember_window;
	general["single_instance"] = v.single_instance;
	general["theme"] = name_of(theme_names, v.theme);
	general["check_for_updates"] = v.check_for_updates;

	json& playback = object_at(document, "playback");
	playback["seek_step"] = v.seek_step;
	playback["seek_step_long"] = v.seek_step_long;
	playback["wheel"] = name_of(wheel_names, v.wheel);
	playback["resume"] = v.resume;
	playback.erase("repeat");
	playback["pause_minimized"] = v.pause_minimized;

	json& playlist = object_at(document, "playlist");
	for (const char* retired : {"add_folder", "append_opened", "remember", "relative_paths"})
		playlist.erase(retired);
	playlist["opening"] = name_of(open_action_names, v.opening);

	json& video = object_at(document, "video");
	video["upscale"] = name_of(upscale_names, v.video.upscale);
	video["sdr_white"] = v.video.sdr_white;
	video["hdr"] = v.video.hdr;
	video["hdr_brightness"] = v.video.hdr_brightness;
	video.erase("hardware_decoding"); // the FFmpeg plugin's setting since it took the built-in player's place

	json& audio = object_at(document, "audio");
	audio["device"] = to_utf8(v.audio_device);
	audio["buffer"] = v.audio_buffer;
	audio["stream_buffer"] = v.stream_buffer;
	audio["volume_step"] = v.volume_step;
	audio["remember_volume"] = v.remember_volume;
	audio["limiter"] = v.limiter;
	audio["exclusive_mode"] = v.exclusive_mode;
	audio["spatial_sound"] = v.spatial_sound;
	audio["audio_delay"] = v.audio_delay;
	audio["resampler"] = name_of(resampler_names, v.conversion.resampler);
	audio["filter_length"] = v.conversion.zero_crossings;
	audio["keep_pitch"] = v.conversion.keep_pitch;
	audio["center_level"] = level_value(v.conversion.levels.center);
	audio["surround_level"] = level_value(v.conversion.levels.surround);
	audio["height_level"] = level_value(v.conversion.levels.height);
	audio["lfe_level"] = level_value(v.conversion.levels.lfe);
	audio["speaker_layout"] = v.conversion.speaker_layout;
	audio["prevent_clipping"] = v.conversion.prevent_clipping;
	audio["upmix"] = name_of(upmix_names, v.conversion.upmix);
	audio["subwoofer_crossover"] = crossover_value(v.conversion.subwoofer_crossover);
	audio["balance"] = v.conversion.balance;
	audio["mono"] = v.conversion.mono;
	audio["headphone_virtualization"] = v.conversion.headphone_virtualization;
	audio["hrtf_path"] = to_utf8(v.conversion.hrtf_path);
	audio["crossfeed"] = name_of(crossfeed_names, v.conversion.crossfeed);
	audio["replay_gain"] = name_of(replay_gain_names, v.replay_gain.mode);
	audio["replay_gain_preamp"] = int(std::lround(v.replay_gain.preamp));
	audio["replay_gain_untagged"] = int(std::lround(v.replay_gain.untagged_gain));
	audio["replay_gain_prevent_clipping"] = v.replay_gain.prevent_clipping;
	audio["languages"] = v.audio_languages;

	json& plugins = object_at(document, "plugins");
	plugins["disabled"] = v.disabled_plugins;
	json handlers = json::object();
	for (const remembered_handler& r : v.file_handlers)
		handlers[r.extension] = r.handler;
	plugins["file_handlers"] = std::move(handlers);
	plugins["settings"] = v.plugin_settings;
	return m_file.save(std::move(document));
}

}
