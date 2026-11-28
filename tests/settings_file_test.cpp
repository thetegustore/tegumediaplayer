// Reading and writing the settings file, including values that are missing or from a newer version.
// Each test works in a folder of its own under the temporary folder.

#include "settings/settings_file.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <windows.h>

using namespace tegu;
using test::read_text;
using test::temporary_folder;
using test::write_text;

namespace {

void missing_file_gives_defaults() {
	temporary_folder folder;
	settings_file file(folder.path / "settings.json");
	CHECK(file.load() == settings{});
}

void keys_it_doesnt_know_survive_a_save() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"later": {"x": 1}, "audio": {"remember_volume": true, "zoom": 2}})");

	settings_file file(path);
	settings values = file.load();
	CHECK(values.remember_volume);
	values.remember_volume = false;
	CHECK(file.save(values));

	nlohmann::json saved = nlohmann::json::parse(read_text(path));
	CHECK(saved["later"]["x"] == 1);
	CHECK(saved["audio"]["zoom"] == 2);
	CHECK(saved["audio"]["remember_volume"] == false);
}

// Settings the player no longer has leave the file on the next save
void saving_drops_retired_settings() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"general": {"start_volume": "fixed", "remember_mute": true}, "playlist": {"add_folder": true, "remember": false}})");
	settings_file file(path);
	CHECK(file.save(file.load()));
	nlohmann::json saved = nlohmann::json::parse(read_text(path));
	CHECK(!saved["general"].contains("start_volume") && !saved["general"].contains("remember_mute"));
	CHECK(!saved["playlist"].contains("add_folder") && !saved["playlist"].contains("remember"));
}

void wrong_types_give_defaults() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"audio": {"device": 5}})");
	CHECK(settings_file(path).load() == settings{});
	write_text(path, R"({"general": "remember_window"})");
	CHECK(settings_file(path).load() == settings{});
	write_text(path, R"({"general": {"duration": true, "remember_window": 1}, "audio": {"languages": "jpn", "remember_volume": 0}})");
	CHECK(settings_file(path).load() == settings{});

	// Plugin settings are text, so values of other types are left out
	write_text(path, R"({"plugins": {"settings": {"openmpt": {"filter": 2, "label": "mine"}, "broken": 5}}})");
	CHECK((settings_file(path).load().plugin_settings == std::map<std::string, plugin_setting_values>{{"openmpt", {{"label", "mine"}}}}));
}

void unknown_choices_give_defaults() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"general": {"duration": "elapsed", "theme": "sepia"}, "video": {"upscale": "lanczos"}, "audio": {"speaker_layout": "99.9", "upmix": "surround", "subwoofer_crossover": "low", "crossfeed": "extreme", "replay_gain": "loudest"}})");
	CHECK(settings_file(path).load() == settings{});
}

void every_setting_loads_back() {
	temporary_folder folder;
	settings values;
	values.duration = duration_display::remaining;
	values.remember_window = false;
	values.single_instance = true;
	values.theme = color_mode::dark;
	values.check_for_updates = false;
	values.seek_step = 10;
	values.seek_step_long = 120;
	values.wheel = wheel_action::seek;
	values.resume = true;
	values.pause_minimized = true;
	values.opening = open_action::add;
	values.video = {upscale_filter::nearest, 300, false, 60};
	values.audio_device = L"{0.0.0.00000000}.{device}";
	values.stream_buffer = 500;
	values.volume_step = 2;
	values.remember_volume = false;
	values.limiter = false;
	values.exclusive_mode = true;
	values.spatial_sound = true;
	values.audio_delay = 250;
	values.conversion = {resampler_kind::cubic, 32, false, {downmix_factor(-6), downmix_factor(-4.5), 0, downmix_factor(0)}, "5.1", true, upmix_mode::matrix, 80, -35, true, true, L"C:\\hrtf\\kemar.sofa", crossfeed_level::cmoy};
	values.replay_gain = {replay_gain_mode::album, 6, -8, false};
	values.audio_languages = {"jpn", "eng"};
	values.disabled_plugins = {"chiptune"};
	values.file_handlers = {{"", "ffmpeg"}, {"xm", "openmpt"}};
	values.plugin_settings = {{"openmpt", {{"filter", "2"}, {"label", "mine"}}}, {"organya", {{"soundbank", "C:\\bank.wdb"}}}};
	CHECK(settings_file(folder.path / "settings.json").save(values));
	CHECK(settings_file(folder.path / "settings.json").load() == values);
}

// Files from before playlists turn repeat on with true, which the state file takes over
void repeat_from_older_files_carries_over_once() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"playback": {"repeat": false}})");
	settings_file off(path);
	off.load();
	CHECK(!off.repeated_file());

	write_text(path, R"({"playback": {"repeat": true}})");
	settings_file on(path);
	on.load();
	CHECK(on.repeated_file());
	CHECK(on.save(settings{}));
	CHECK(!on.repeated_file());
	CHECK(!nlohmann::json::parse(read_text(path))["playback"].contains("repeat"));
}

// Files from before the FFmpeg plugin name the built-in FFmpeg player, whose place the plugin took
void the_built_in_ffmpeg_player_becomes_the_plugin() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"plugins": {"file_handlers": {"mod": ":ffmpeg", "xm": "openmpt"}}})");
	CHECK((settings_file(path).load().file_handlers == std::vector<remembered_handler>{{"mod", "ffmpeg"}, {"xm", "openmpt"}}));
}

// The built-in player's hardware decoding option becomes the plugin's, which leaves the video
// settings on the next save
void hardware_decoding_moves_to_the_plugin() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"video": {"hardware_decoding": false}})");
	settings_file file(path);
	settings values = file.load();
	CHECK((values.plugin_settings == std::map<std::string, plugin_setting_values>{{"ffmpeg", {{"hardware_decoding", "0"}}}}));
	CHECK(file.save(values));
	nlohmann::json saved = nlohmann::json::parse(read_text(path));
	CHECK(!saved["video"].contains("hardware_decoding"));
	CHECK(saved["plugins"]["settings"]["ffmpeg"]["hardware_decoding"] == "0");

	// A value of the plugin's own wins
	write_text(path, R"({"video": {"hardware_decoding": false}, "plugins": {"settings": {"ffmpeg": {"hardware_decoding": "1"}}}})");
	CHECK(settings_file(path).load().plugin_settings["ffmpeg"]["hardware_decoding"] == "1");
}

// Levels are decibels in the file, as the steps of 6 dB to a halving go, or off
void downmix_levels_read_as_decibels() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"audio": {"center_level": -6, "surround_level": "off", "height_level": 12, "lfe_level": "loud"}})");
	downmix_levels levels = settings_file(path).load().conversion.levels;
	CHECK(levels.center == 0.5);
	CHECK(levels.surround == 0);
	CHECK(levels.height == 1); // above 0 dB, brought down to it
	CHECK(levels.lfe == downmix_levels{}.lfe);
	CHECK(downmix_factor(-3) == downmix_levels{}.center);
}

void numbers_out_of_range_come_into_range() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "settings.json";
	write_text(path, R"({"playback": {"seek_step": 0, "seek_step_long": 9000}, "video": {"sdr_white": 5000, "hdr_brightness": 1}, "audio": {"volume_step": -3, "balance": -500, "subwoofer_crossover": 10}})");
	settings values = settings_file(path).load();
	CHECK(values.seek_step == seek_step_range.min);
	CHECK(values.seek_step_long == seek_step_range.max);
	CHECK(values.video.sdr_white == sdr_white_range.max);
	CHECK(values.video.hdr_brightness == hdr_brightness_range.min);
	CHECK(values.volume_step == volume_step_range.min);
	CHECK(values.conversion.balance == balance_range.min);
	CHECK(values.conversion.subwoofer_crossover == 40);

	write_text(path, R"({"audio": {"balance": 500, "subwoofer_crossover": 900}})");
	values = settings_file(path).load();
	CHECK(values.conversion.balance == balance_range.max);
	CHECK(values.conversion.subwoofer_crossover == 200);

	write_text(path, R"({"audio": {"subwoofer_crossover": "off"}})");
	CHECK(settings_file(path).load().conversion.subwoofer_crossover == 0);

	write_text(path, R"({"audio": {"replay_gain_preamp": 99, "replay_gain_untagged": -99, "audio_delay": -5, "stream_buffer": 99999}})");
	values = settings_file(path).load();
	CHECK(values.replay_gain.preamp == replay_gain_range.max);
	CHECK(values.replay_gain.untagged_gain == replay_gain_range.min);
	CHECK(values.audio_delay == audio_delay_range.min);
	CHECK(values.stream_buffer == stream_buffer_range.max);
}

void default_path_is_in_app_data() {
	wchar_t app_data[MAX_PATH] = {};
	GetEnvironmentVariableW(L"APPDATA", app_data, MAX_PATH);
	CHECK(settings_file::default_path() == std::filesystem::path(app_data) / L"Tegu Media Player" / L"settings.json");
}

}

int main() {
	const test::test_case tests[] = {
		{"missing_file_gives_defaults", missing_file_gives_defaults},
		{"keys_it_doesnt_know_survive_a_save", keys_it_doesnt_know_survive_a_save},
		{"saving_drops_retired_settings", saving_drops_retired_settings},
		{"wrong_types_give_defaults", wrong_types_give_defaults},
		{"unknown_choices_give_defaults", unknown_choices_give_defaults},
		{"every_setting_loads_back", every_setting_loads_back},
		{"repeat_from_older_files_carries_over_once", repeat_from_older_files_carries_over_once},
		{"the_built_in_ffmpeg_player_becomes_the_plugin", the_built_in_ffmpeg_player_becomes_the_plugin},
		{"hardware_decoding_moves_to_the_plugin", hardware_decoding_moves_to_the_plugin},
		{"downmix_levels_read_as_decibels", downmix_levels_read_as_decibels},
		{"numbers_out_of_range_come_into_range", numbers_out_of_range_come_into_range},
		{"default_path_is_in_app_data", default_path_is_in_app_data},
	};
	return test::run_tests(tests);
}
