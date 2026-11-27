#pragma once

#include "app/command.hpp"
#include "settings/app_state.hpp"

#include <optional>
#include <string>
#include <vector>

#include <windows.h>

namespace tegu {

// What the menu bar's items show: which can be used now, which are turned on, the seek steps in
// their text, the handlers Open with lists, and the sub-tracks of the open file
struct menu_state {
	bool has_media = false;
	bool has_audio = false; // the open file has audio, and a plugin's encoder can export it
	bool muted = false;
	repeat_mode repeat = repeat_mode::off;
	bool shuffle = false;
	bool fullscreen = false;
	bool playlist_shown = false;
	bool has_items = false;         // the playlist isn't empty
	bool has_next_item = false;     // in the playlist
	bool has_previous_item = false;
	int seek_step = 0; // seconds
	int seek_step_long = 0;
	std::vector<std::wstring> handlers; // the names Open with lists
	int current_handler = -1;           // the one playing the open file, or -1
	std::vector<std::wstring> sub_tracks; // the names, for a file with more than one
	int current_sub_track = -1;           // the one playing, or -1
	std::vector<std::wstring> visualizers; // the names the Visualizer menu lists after None
	int current_visualizer = -1;           // the one chosen, or -1 for None
};

// Makes the main window's menu bar for the state, whose items send WM_COMMAND with the id menu_id()
// gives their command. The caller owns the menu, as a window's menu or until DestroyMenu.
HMENU create_main_menu(const menu_state& state);

// Grays out the items the state rules out, checks the ones it turns on, and shows its seek steps.
void update_main_menu(HMENU menu, const menu_state& state);

UINT menu_id(command c);

// The command of a menu bar item, or none for an id that isn't one
std::optional<command> command_for_menu_id(UINT id);

// The position in menu_state::handlers of an Open with item, or none for an id that isn't one
std::optional<size_t> open_with_index(UINT id);

// The position in menu_state::sub_tracks of a Sub-track item, or none for an id that isn't one
std::optional<size_t> sub_track_index(UINT id);

// The position in menu_state::visualizers of a Visualizer item, -1 for None, or none for an id that
// isn't one
std::optional<int> visualizer_index(UINT id);

}
