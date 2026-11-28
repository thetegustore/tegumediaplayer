#pragma once

#include "app/command.hpp"
#include "app/control_bar.hpp"
#include "app/main_menu.hpp"
#include "app/playlist/playlist_panel.hpp"
#include "app/theme/palette.hpp"
#include "playlist/folder_files.hpp"
#include "playlist/playlist.hpp"
#include "settings/app_state_file.hpp"
#include "settings/settings_file.hpp"
#include "util/ui_string.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

namespace tegu {

class about_window;
class export_window;
class media_describer;
class media_info_window;
class options_window;
enum class info_tab_id;
class player;

// The player's top-level window. It holds the menu bar, the video and the control bar, and turns
// the user's input into player commands.
class main_window {
public:
	explicit main_window(HINSTANCE instance);
	~main_window();

	main_window(const main_window&) = delete;
	main_window& operator=(const main_window&) = delete;

	// With single instance on in the settings and a player already running, gives it the file to
	// open, or only brings it forward for an empty path, and returns true. Then this player should
	// exit without creating its window. Call it before create().
	bool send_to_running_player(const std::wstring& path);

	bool create(int show_command);

	// Makes a new playlist of the files, the files in the folders and the items of the playlist files,
	// and plays its first item, where it stopped last time when the settings resume files. With the
	// option on, they go at the end of the playlist instead. With the folder option on, one file goes
	// in the playlist with the other files of its folder and plays first.
	void open(std::vector<std::filesystem::path> paths);

	// Hands a message to an owned window, such as the options window, when it is meant for one of
	// them, for keyboard navigation. Returns true when a window took the message, and then the loop must not dispatch it.
	bool route_dialog_message(MSG& msg);

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	LRESULT handle_video(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

	// Carries out the command. Returns false when it can't act now, such as a seek without a file.
	bool run(command c);
	bool key_down(WPARAM key);
	void show_options();
	void show_about();
	void show_export();

	// Asks GitHub in the background whether a newer release is out. A newer release is always
	// announced, and the answer otherwise only when announce is true.
	void check_for_updates(bool announce);
	void take_update_answer(LPARAM answer);
	void show_media_info(info_tab_id tab);
	void save_settings();
	void save_state();
	void apply_settings();

	// Whether the settings and the system ask for the dark mode
	bool wants_dark() const;

	// The plugins the player uses that the user didn't turn off
	std::vector<plugin_description> enabled_plugins() const;

	// The IDs of what Open with lists: the enabled plugins that play files
	std::vector<std::string> open_with_handlers() const;

	// The IDs of the enabled visualizers, which the Visualizer menu lists after None
	std::vector<std::string> visualizer_ids() const;

	// Gives the player the visualizer the Audio menu chose, or none while its plugin is turned off
	void apply_visualizer();

	// What the file should open with: the one handler that claims it, the one remembered for files
	// like it, or the one the user picks when asked. Nothing when the user cancels.
	std::optional<std::string> choose_handler(const std::wstring& path);

	// Plays the sub-track of the open file from its start. Returns false when the file has no such
	// sub-track.
	bool open_sub_track(int index);

	// Which extensions files in folders need to go in a playlist: those of the media types and those
	// the enabled plugins claim
	extension_filter media_filter() const;

	// The playlist items of the files, the files in the folders and the items of the playlist files.
	// A playlist file that can't be read is an item itself, which reports why when it plays.
	std::vector<playlist_item> items_from(const std::vector<std::filesystem::path>& paths) const;

	// Puts the items of the paths at the end of the playlist, and plays the first of them when no
	// file is open
	void add_to_playlist(const std::vector<std::filesystem::path>& paths);

	// The playlist file the item that plays came from, empty when there is none
	std::wstring current_playlist_file() const;

	// Plays the playlist's item. Returns false when the user cancels choosing what opens it.
	bool play_item(size_t index);

	// Gives the item that plays the length and the title its file has
	void take_up_item_details();

	// Asks the describer about the files of items without a title or a length
	void ask_item_details();

	// Gives the items the titles and lengths of the files the describer read
	void take_descriptions();

	// The player repeats the file, and the playlist itself
	repeat_mode repeat() const;
	void set_repeat(repeat_mode mode);

	bool save_playlist(); // whether the playlist was saved
	bool ask_to_save_playlist(string_id question); // false when the user canceled

	// Themes the title bar, the menus, the control bar and the owned windows in the mode asked for
	void apply_color_mode();
	void remember_position();
	menu_state current_menu_state() const;
	void layout();
	void set_fullscreen(bool fullscreen);
	void show_controls();
	void hide_controls();
	void update_title();
	void update_bar();
	void change_volume(int step_percent, int steps);
	void change_speed(int steps);
	bool seek_by(int step_seconds, int steps); // false without a file or a position to seek from

	HINSTANCE m_instance;
	HWND m_hwnd = nullptr;
	HWND m_video = nullptr;
	HMENU m_menu = nullptr;
	control_bar m_bar;
	palette m_colors = make_palette(false); // for the menu bar
	std::unique_ptr<player> m_player;
	std::unique_ptr<media_describer> m_describer; // reads the titles and lengths of the playlist's files
	playlist m_playlist;
	playlist_panel m_panel; // shows m_playlist

	settings_file m_settings_file;
	settings m_settings;
	app_state_file m_state_file;
	app_state m_state; // as loaded, updated with the run's state when saved
	HANDLE m_instance_mutex = nullptr;
	std::unique_ptr<options_window> m_options;
	std::unique_ptr<about_window> m_about;
	std::unique_ptr<media_info_window> m_media_info;
	std::unique_ptr<export_window> m_export;

	bool m_fullscreen = false;
	WINDOWPLACEMENT m_windowed_placement = {sizeof(WINDOWPLACEMENT)};
	bool m_controls_hidden = false;
	POINT m_last_cursor = {-1, -1};
	int m_wheel_delta = 0; // less than a notch, not yet acted on
	bool m_paused_by_minimize = false;
	bool m_update_check_running = false;
	bool m_update_announce = false; // the running check should report an answer that isn't a newer release
	std::vector<std::filesystem::path> m_handed_over; // files other starts of the player passed, not yet opened
};

}
