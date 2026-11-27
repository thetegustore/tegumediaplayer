#include "settings/settings_file.hpp"

#include "settings/app_data.hpp"
#include "util/utf8.hpp"

#include <algorithm>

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

void read_in_range(const json* parent, const char* key, int_range range, int& out) {
	read_integer(parent, key, out);
	out = std::clamp(out, range.min, range.max);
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
	read_in_range(audio, "volume_step", volume_step_range, v.volume_step);
	read_bool(audio, "remember_volume", v.remember_volume);
	read_bool(audio, "limiter", v.limiter);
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
	audio["volume_step"] = v.volume_step;
	audio["remember_volume"] = v.remember_volume;
	audio["limiter"] = v.limiter;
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
