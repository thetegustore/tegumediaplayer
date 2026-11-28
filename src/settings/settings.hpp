#pragma once

#include "audio/audio_conversion.hpp"
#include "audio/audio_output.hpp"
#include "player/replay_gain.hpp"
#include "player/stream_buffer.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_settings.hpp"
#include "video/video_options.hpp"

#include <map>
#include <string>
#include <vector>

namespace tegu {

// What the control bar shows right of the seek bar
enum class duration_display {
	total, // the length of the file
	remaining, // the time left to play, with a minus sign
};

// What opening a file does to the playlist, other than dropping it on the playlist panel
enum class open_action {
	replace, // the file starts a new playlist
	add,     // the file goes at the end of the playlist
};

// The colors of the player's windows
enum class color_mode {
	system, // light or dark as Windows' color settings choose for apps
	light,
	dark,
};

// What the mouse wheel does over the video
enum class wheel_action {
	volume,
	seek, // by the short seek step, forward when turned up
};

// The values a whole-number setting may take. The settings file brings others into the range.
struct int_range {
	int min;
	int max;
};
inline constexpr int_range seek_step_range = {1, 600};
inline constexpr int_range volume_step_range = {1, 50};
inline constexpr int_range audio_buffer_range = {10, 1000};
inline constexpr int_range stream_buffer_range = {0, 2000}; // milliseconds
inline constexpr int_range sdr_white_range = {80, 500};
inline constexpr int_range hdr_brightness_range = {10, 200};
inline constexpr int_range filter_length_range = {resampler::min_zero_crossings, resampler::max_zero_crossings};
inline constexpr int_range balance_range = {-100, 100};
inline constexpr int_range audio_delay_range = {0, 1000}; // milliseconds
inline constexpr int_range replay_gain_range = {-20, 20}; // decibels of the preamp and the untagged gain

// What the user sets in the options window, kept between runs. Each value has its default here, for
// when the settings file doesn't give one.
struct settings {
	// General
	duration_display duration = duration_display::total;
	bool remember_window = true; // the window opens where and as large as it was last
	bool single_instance = false; // files open in the running player instead of a new window
	color_mode theme = color_mode::system;
	bool check_for_updates = true; // asks GitHub for a newer release when the player starts

	// Playback
	int seek_step = 5; // seconds
	int seek_step_long = 30; // seconds
	wheel_action wheel = wheel_action::volume;
	bool resume = false; // files start where they stopped last time
	bool pause_minimized = false;

	// Playlist
	open_action opening = open_action::replace;

	// Video
	video_options video;

	// Audio
	std::wstring audio_device; // endpoint ID, empty for the default device
	int audio_buffer = default_buffer_milliseconds; // milliseconds of audio the device's buffer holds
	int stream_buffer = default_stream_buffer_milliseconds; // milliseconds of decoded audio held ahead of the device
	int volume_step = 5; // percent
	bool remember_volume = true; // a run starts at the volume and mute of the last, but no louder than 100%
	bool limiter = true;
	bool exclusive_mode = false; // the device plays only the player's audio, at the file's format where it takes it
	bool spatial_sound = false;  // through the spatial sound Windows has on for the device
	int audio_delay = 0;         // milliseconds the speakers take on top of what the device reports
	audio_conversion conversion; // the resampler and the downmix levels
	replay_gain_options replay_gain;
	std::vector<std::string> audio_languages; // language tags in order of preference, such as "jpn"

	// Plugins
	std::vector<std::string> disabled_plugins; // IDs of plugins the user turned off
	std::vector<remembered_handler> file_handlers; // what files with each extension always open with, in the extensions' order
	std::map<std::string, plugin_setting_values> plugin_settings; // what the user set for each plugin, by plugin ID

	bool operator==(const settings&) const = default;
};

}
