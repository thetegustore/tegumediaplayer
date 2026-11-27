#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace tegu {

// Where the main window was, in the workspace coordinates of GetWindowPlacement
struct window_place {
	int left = 0;
	int top = 0;
	int right = 0;
	int bottom = 0;
	bool maximized = false;

	bool operator==(const window_place&) const = default;
};

// What plays again after the end
enum class repeat_mode {
	off,
	playlist, // the first item of the playlist after the last
	file,     // the file that plays, with no gap at the loop
};

// A column the playlist panel shows after the title, which takes the width the others leave
struct playlist_column {
	std::string id; // "file_name", "path" or "length"
	int width = 0;  // pixels at 96 DPI, 0 for the column's own width

	bool operator==(const playlist_column&) const = default;
};

// Where a file stopped playing
struct file_position {
	std::wstring path;
	int seconds = 0; // from the start of the media

	bool operator==(const file_position&) const = default;
};

// What the export window shows again, from the last export
struct export_choices {
	std::string format;                   // the ID of the format, empty before the first export
	std::map<std::string, int> qualities; // the index of the quality last chosen for each format's ID
	int sample_rate = 0;                  // in Hz, 0 for the source's
	std::string layout;                   // the name of the speaker layout in tegu/layouts.h, empty for the source's
	std::wstring folder;                  // that the last export went to, empty before the first

	bool operator==(const export_choices&) const = default;
};

// What the player remembers from its last run that the user doesn't set as an option. Each value
// has its default here, for when the state file doesn't give one.
struct app_state {
	float volume = 1; // as the player takes it, with 1 for 100%
	bool muted = false;
	std::optional<window_place> window;
	std::vector<file_position> positions; // the most recently played file first

	std::optional<repeat_mode> repeat; // none when the state file has none
	bool shuffle = false;
	bool playlist_shown = false; // the playlist panel beside the video
	int playlist_width = 0;      // of the panel in pixels at 96 DPI, 0 for its default width
	std::optional<std::vector<playlist_column>> playlist_columns; // none for the panel's own choice
	std::string visualizer; // the ID of the visualizer plugin chosen in the Audio menu, empty for none
	export_choices last_export;

	bool operator==(const app_state&) const = default;
};

// How many files keep their positions
inline constexpr size_t max_positions = 200;

// Seconds at either end of a file in which stopping doesn't count, so the file starts over
inline constexpr int resume_margin = 10;

// Puts the file first in the positions, at the second it stopped at, and drops the oldest past
// max_positions. Stopping within resume_margin of the start or the end forgets the file instead.
// The duration is NAN when unknown, and then only the start counts.
void remember_position(app_state& state, const std::wstring& path, double seconds, double duration);

// The second the file stopped at last time, or 0 when it has no position. Paths match without
// regard to case.
int resume_position(const app_state& state, const std::wstring& path);

}
