// Reading and writing the remembered state, apart from the settings. Each test works in a folder of
// its own under the temporary folder.

#include "settings/app_state_file.hpp"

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
	CHECK(app_state_file(folder.path / "state.json").load() == app_state{});
}

void saved_state_loads_back() {
	temporary_folder folder;
	app_state values;
	values.volume = 1.35f;
	values.muted = true;
	values.window = window_place{-1900, 40, -900, 700, true};
	values.positions = {{L"C:\\videos\\a.mkv", 75}, {L"D:\\\u00e9t\u00e9.mp4", 3600}};
	values.repeat = repeat_mode::playlist;
	values.shuffle = true;
	values.playlist_shown = true;
	values.playlist_width = 320;
	values.playlist_columns = std::vector<playlist_column>{{"path", 300}, {"length"}};
	values.visualizer = "milkdrop3";
	values.last_export = {"flac", {{"flac", 1}, {"mp3", 4}}, 48000, "5.1(side)", L"D:\\m\u00fasica"};
	CHECK(app_state_file(folder.path / "state.json").save(values));
	CHECK(app_state_file(folder.path / "state.json").load() == values);
}

// The playlist isn't kept between runs, so saving drops the one an older version kept, and keeps the
// rest of the playlist's state
void saving_drops_a_kept_playlist() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "state.json";
	write_text(path, R"({"playlist": {"items": [{"location": "a.mp3"}], "current": 0, "shuffle": true}})");
	app_state_file file(path);
	app_state values = file.load();
	CHECK(values.shuffle);
	CHECK(file.save(values));
	nlohmann::json playlist = nlohmann::json::parse(read_text(path))["playlist"];
	CHECK(!playlist.contains("items") && !playlist.contains("current") && playlist["shuffle"] == true);
}

void export_choices_of_the_wrong_type_are_left_out() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "state.json";
	write_text(path, R"({"export": {"format": 5, "sample_rate": "high", "qualities": {"mp3": 2, "flac": "best", "wav": -1}}})");
	export_choices choices = app_state_file(path).load().last_export;
	CHECK(choices.format.empty() && choices.sample_rate == 0);
	const std::map<std::string, int> expected = {{"mp3", 2}};
	CHECK(choices.qualities == expected);
}

// A state file from before layouts gives the channel count of a mix down, which becomes its layout
void an_old_channel_count_becomes_a_layout() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "state.json";
	const std::pair<const char*, const char*> counts[] = {{"0", ""}, {"1", "mono"}, {"2", "stereo"}};
	for (const auto& [count, layout] : counts) {
		write_text(path, std::string(R"({"export": {"channels": )") + count + "}}");
		app_state_file file(path);
		app_state values = file.load();
		CHECK(values.last_export.layout == layout);
		CHECK(file.save(values));
		nlohmann::json exported = nlohmann::json::parse(read_text(path))["export"];
		CHECK(!exported.contains("channels") && exported["layout"] == layout);
	}
}

void window_without_area_is_left_out() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "state.json";
	write_text(path, R"({"window": {"left": 100, "top": 100, "right": 100, "bottom": 400}})");
	CHECK(!app_state_file(path).load().window);
}

void positions_without_a_path_or_time_are_left_out() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "state.json";
	write_text(path, R"({"positions": [{"path": "a.mkv", "seconds": 30}, {"seconds": 30}, {"path": "b.mkv"}, 5]})");
	std::vector<file_position> expected = {{L"a.mkv", 30}};
	CHECK(app_state_file(path).load().positions == expected);
}

void volume_is_a_whole_percent_in_the_file() {
	temporary_folder folder;
	app_state_file file(folder.path / "state.json");
	CHECK(file.save({.volume = 0.654f}));
	CHECK(nlohmann::json::parse(read_text(file.path()))["volume"] == 65);
}

void wrong_types_give_defaults() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "state.json";
	write_text(path, R"({"volume": "loud"})");
	CHECK(app_state_file(path).load() == app_state{});
	write_text(path, R"({"volume": 0.5})");
	CHECK(app_state_file(path).load() == app_state{});
	write_text(path, R"({"repeat": "sometimes"})");
	CHECK(app_state_file(path).load() == app_state{});
}

void default_path_is_beside_the_settings() {
	wchar_t app_data[MAX_PATH] = {};
	GetEnvironmentVariableW(L"APPDATA", app_data, MAX_PATH);
	CHECK(app_state_file::default_path() == std::filesystem::path(app_data) / L"Tegu Media Player" / L"state.json");
}

}

int main() {
	const test::test_case tests[] = {
		{"missing_file_gives_defaults", missing_file_gives_defaults},
		{"saved_state_loads_back", saved_state_loads_back},
		{"export_choices_of_the_wrong_type_are_left_out", export_choices_of_the_wrong_type_are_left_out},
		{"an_old_channel_count_becomes_a_layout", an_old_channel_count_becomes_a_layout},
		{"window_without_area_is_left_out", window_without_area_is_left_out},
		{"saving_drops_a_kept_playlist", saving_drops_a_kept_playlist},
		{"positions_without_a_path_or_time_are_left_out", positions_without_a_path_or_time_are_left_out},
		{"volume_is_a_whole_percent_in_the_file", volume_is_a_whole_percent_in_the_file},
		{"wrong_types_give_defaults", wrong_types_give_defaults},
		{"default_path_is_beside_the_settings", default_path_is_beside_the_settings},
	};
	return test::run_tests(tests);
}
