// The menu bar's items, their commands, and how the playback state grays and checks them

#include "app/main_menu.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"

#include <string>

using namespace tegu;

namespace {

// The menu bar, destroyed after the test
struct menu {
	HMENU handle = create_main_menu({.seek_step = 5, .seek_step_long = 30});
	~menu() { DestroyMenu(handle); }

	UINT state(command c) const { return GetMenuState(handle, menu_id(c), MF_BYCOMMAND); }

	std::wstring text(command c) const {
		wchar_t buffer[128] = {};
		GetMenuStringW(handle, menu_id(c), buffer, int(std::size(buffer)), MF_BYCOMMAND);
		return buffer;
	}
};

void menus_come_in_order() {
	menu m;
	namespace s = str::main_menu;
	string_id titles[] = {s::media_menu, s::playback_menu, s::audio_menu, s::video_menu, s::subtitle_menu, s::tools_menu, s::view_menu, s::help_menu};
	CHECK(GetMenuItemCount(m.handle) == int(std::size(titles)));
	for (UINT i = 0; i < std::size(titles); i++) {
		wchar_t buffer[64] = {};
		GetMenuStringW(m.handle, i, buffer, int(std::size(buffer)), MF_BYPOSITION);
		CHECK(std::wstring(buffer) == ui_string(titles[i]));
	}
}

void menus_without_items_are_grayed() {
	menu m;
	for (UINT i = 0; i < UINT(GetMenuItemCount(m.handle)); i++) {
		HMENU popup = GetSubMenu(m.handle, int(i));
		bool empty = GetMenuItemCount(popup) == 0;
		CHECK(bool(GetMenuState(m.handle, i, MF_BYPOSITION) & MF_GRAYED) == empty);
	}
	CHECK(GetMenuItemCount(GetSubMenu(m.handle, 4)) == 0); // Subtitle
}

void items_map_back_to_their_commands() {
	menu m;
	for (command c : {command::open, command::exit, command::toggle_pause, command::seek_forward_long, command::next_audio_track, command::media_info, command::codec_info, command::options, command::check_for_updates, command::about}) {
		CHECK(m.state(c) != UINT(-1));
		CHECK(command_for_menu_id(menu_id(c)) == c);
	}
}

void commands_without_an_item_map_to_nothing() {
	menu m;
	CHECK(m.state(command::leave_fullscreen) == UINT(-1));
	CHECK(!command_for_menu_id(menu_id(command::leave_fullscreen)));
	CHECK(!command_for_menu_id(0));
	CHECK(!command_for_menu_id(60000));
}

void items_show_their_seconds_and_shortcut() {
	namespace s = str::main_menu;
	namespace k = str::key_bindings;
	menu m;
	CHECK(m.text(command::open) == std::wstring(ui_string(s::open)) + L"\t" + format_ui_string(k::with_ctrl, ui_string(k::o)));
	CHECK(m.text(command::seek_back) == format_ui_string(s::back_short, 5) + L"\t" + std::wstring(ui_string(k::left)));
	CHECK(m.text(command::seek_forward_long) == format_ui_string(s::forward_long, 30) + L"\t" + format_ui_string(k::with_ctrl, ui_string(k::right)));
	CHECK(m.text(command::options) == ui_string(s::options));
	CHECK(m.text(command::media_info) == std::wstring(ui_string(s::media_information)) + L"\t" + format_ui_string(k::with_ctrl, ui_string(k::i)));
	CHECK(m.text(command::codec_info) == std::wstring(ui_string(s::codec_information)) + L"\t" + format_ui_string(k::with_ctrl, ui_string(k::j)));
}

void seek_items_follow_the_steps() {
	menu m;
	update_main_menu(m.handle, {.seek_step = 10, .seek_step_long = 120});
	namespace s = str::main_menu;
	namespace k = str::key_bindings;
	CHECK(m.text(command::seek_forward) == format_ui_string(s::forward_short, 10) + L"\t" + std::wstring(ui_string(k::right)));
	CHECK(m.text(command::seek_back_long) == format_ui_string(s::back_long, 120) + L"\t" + format_ui_string(k::with_ctrl, ui_string(k::left)));
}

void playback_items_are_grayed_without_media() {
	menu m;
	update_main_menu(m.handle, {});
	CHECK(m.state(command::toggle_pause) & MF_GRAYED);
	CHECK(m.state(command::step_frame) & MF_GRAYED);
	CHECK(!(m.state(command::open) & MF_GRAYED));
	CHECK(!(m.state(command::repeat_file) & MF_GRAYED));

	update_main_menu(m.handle, {.has_media = true});
	CHECK(!(m.state(command::toggle_pause) & MF_GRAYED));
}

void toggles_are_checked_by_the_state() {
	menu m;
	update_main_menu(m.handle, {.muted = true, .repeat = repeat_mode::off, .fullscreen = true});
	CHECK(m.state(command::toggle_mute) & MF_CHECKED);
	CHECK(!(m.state(command::repeat_file) & MF_CHECKED));
	CHECK(m.state(command::toggle_fullscreen) & MF_CHECKED);
	CHECK(!(m.state(command::open) & MF_CHECKED));

	update_main_menu(m.handle, {.repeat = repeat_mode::file, .shuffle = true, .playlist_shown = true});
	CHECK(!(m.state(command::toggle_mute) & MF_CHECKED));
	CHECK(m.state(command::repeat_file) & MF_CHECKED);
	CHECK(m.state(command::toggle_shuffle) & MF_CHECKED);
	CHECK(m.state(command::toggle_playlist) & MF_CHECKED);
}

// One of Off, Playlist and File is checked, as a choice
void repeat_checks_its_mode() {
	menu m;
	for (repeat_mode mode : {repeat_mode::off, repeat_mode::playlist, repeat_mode::file}) {
		update_main_menu(m.handle, {.repeat = mode});
		CHECK(bool(m.state(command::repeat_off) & MF_CHECKED) == (mode == repeat_mode::off));
		CHECK(bool(m.state(command::repeat_playlist) & MF_CHECKED) == (mode == repeat_mode::playlist));
		CHECK(bool(m.state(command::repeat_file) & MF_CHECKED) == (mode == repeat_mode::file));
	}
	MENUITEMINFOW info = {sizeof(info), MIIM_FTYPE};
	GetMenuItemInfoW(m.handle, menu_id(command::repeat_playlist), FALSE, &info);
	CHECK(info.fType & MFT_RADIOCHECK);
}

void playlist_items_follow_the_playlist() {
	menu m;
	update_main_menu(m.handle, {});
	CHECK(m.state(command::next_item) & MF_GRAYED);
	CHECK(m.state(command::previous_item) & MF_GRAYED);
	CHECK(m.state(command::save_playlist) & MF_GRAYED);
	CHECK(!(m.state(command::add_to_playlist) & MF_GRAYED));

	update_main_menu(m.handle, {.has_items = true, .has_next_item = true});
	CHECK(!(m.state(command::next_item) & MF_GRAYED));
	CHECK(m.state(command::previous_item) & MF_GRAYED);
	CHECK(!(m.state(command::save_playlist) & MF_GRAYED));
}

// Export needs a file with audio, not only a file
void export_needs_a_file_with_audio() {
	menu m;
	CHECK(m.state(command::export_audio) & MF_GRAYED);
	update_main_menu(m.handle, {.has_media = true});
	CHECK(m.state(command::export_audio) & MF_GRAYED);
	update_main_menu(m.handle, {.has_media = true, .has_audio = true});
	CHECK(!(m.state(command::export_audio) & MF_GRAYED));
}

// The Open with menu under Media, after Open... and Add to playlist...
constexpr int open_with_position = 2;

HMENU open_with_menu(HMENU bar) {
	return GetSubMenu(GetSubMenu(bar, 0), open_with_position);
}

void open_with_lists_the_handlers_with_the_playing_one_checked() {
	menu m;
	update_main_menu(m.handle, {.has_media = true, .handlers = {L"OpenMPT", L"FFmpeg (built in)"}, .current_handler = 1});
	HMENU open_with = open_with_menu(m.handle);
	CHECK(open_with && GetMenuItemCount(open_with) == 2);
	wchar_t text[64] = {};
	GetMenuStringW(open_with, 0, text, int(std::size(text)), MF_BYPOSITION);
	CHECK(std::wstring(text) == L"OpenMPT");
	CHECK(GetMenuState(open_with, 1, MF_BYPOSITION) & MF_CHECKED);
	CHECK(!(GetMenuState(open_with, 0, MF_BYPOSITION) & MF_CHECKED));

	// Each item's id maps back to its place in the list, and other ids to nothing
	UINT id = GetMenuItemID(open_with, 1);
	CHECK(open_with_index(id) == 1u);
	CHECK(!command_for_menu_id(id));
	CHECK(!open_with_index(menu_id(command::open)));

	// The list follows the state
	update_main_menu(m.handle, {.has_media = true, .handlers = {L"FFmpeg (built in)"}});
	CHECK(GetMenuItemCount(open_with) == 1);
}

void open_with_is_grayed_without_media() {
	menu m;
	update_main_menu(m.handle, {.handlers = {L"FFmpeg (built in)"}});
	CHECK(GetMenuState(GetSubMenu(m.handle, 0), open_with_position, MF_BYPOSITION) & MF_GRAYED);
}

// The Sub-track menu under Playback, after Go to start
constexpr int sub_track_position = 11;

void sub_track_lists_the_sub_tracks_with_the_playing_one_checked() {
	menu m;
	update_main_menu(m.handle, {.has_media = true, .sub_tracks = {L"First", L"Second", L"Third"}, .current_sub_track = 1});
	HMENU playback = GetSubMenu(m.handle, 1);
	HMENU sub_tracks = GetSubMenu(playback, sub_track_position);
	CHECK(sub_tracks && GetMenuItemCount(sub_tracks) == 3);
	CHECK(!(GetMenuState(playback, sub_track_position, MF_BYPOSITION) & MF_GRAYED));
	CHECK(GetMenuState(sub_tracks, 1, MF_BYPOSITION) & MF_CHECKED);
	CHECK(!(GetMenuState(sub_tracks, 0, MF_BYPOSITION) & MF_CHECKED));

	UINT id = GetMenuItemID(sub_tracks, 2);
	CHECK(sub_track_index(id) == 2u);
	CHECK(!open_with_index(id) && !command_for_menu_id(id));
	CHECK(!sub_track_index(menu_id(command::open)));
}

// The Visualizer menu at the end of Audio, after Next audio track and a separator
constexpr int visualizer_position = 6;

void visualizer_lists_none_then_the_visualizers_with_the_chosen_one_checked() {
	menu m;
	update_main_menu(m.handle, {.visualizers = {L"MilkDrop3", L"Bars"}, .current_visualizer = 1});
	HMENU audio = GetSubMenu(m.handle, 2);
	HMENU visualizers = GetSubMenu(audio, visualizer_position);
	CHECK(visualizers && GetMenuItemCount(visualizers) == 3);
	CHECK(!(GetMenuState(audio, visualizer_position, MF_BYPOSITION) & MF_GRAYED));
	CHECK(GetMenuState(visualizers, 2, MF_BYPOSITION) & MF_CHECKED);
	CHECK(!(GetMenuState(visualizers, 0, MF_BYPOSITION) & MF_CHECKED));

	CHECK(visualizer_index(GetMenuItemID(visualizers, 0)) == -1);
	UINT id = GetMenuItemID(visualizers, 2);
	CHECK(visualizer_index(id) == 1);
	CHECK(!open_with_index(id) && !sub_track_index(id) && !command_for_menu_id(id));
	CHECK(!visualizer_index(menu_id(command::open)));

	// None is checked while no visualizer is chosen
	update_main_menu(m.handle, {.visualizers = {L"MilkDrop3"}});
	CHECK(GetMenuState(visualizers, 0, MF_BYPOSITION) & MF_CHECKED);
}

void visualizer_is_grayed_without_visualizers() {
	menu m;
	update_main_menu(m.handle, {});
	CHECK(GetMenuState(GetSubMenu(m.handle, 2), visualizer_position, MF_BYPOSITION) & MF_GRAYED);
}

void next_and_previous_sub_track_stop_at_the_ends() {
	menu m;
	update_main_menu(m.handle, {.has_media = true, .sub_tracks = {L"First", L"Second"}, .current_sub_track = 0});
	CHECK(!(m.state(command::next_sub_track) & MF_GRAYED));
	CHECK(m.state(command::previous_sub_track) & MF_GRAYED);

	update_main_menu(m.handle, {.has_media = true, .sub_tracks = {L"First", L"Second"}, .current_sub_track = 1});
	CHECK(m.state(command::next_sub_track) & MF_GRAYED);
	CHECK(!(m.state(command::previous_sub_track) & MF_GRAYED));
	CHECK(m.text(command::next_sub_track) == std::wstring(ui_string(str::main_menu::next_sub_track)) + L"\t" + std::wstring(ui_string(str::key_bindings::page_down)));
}

void sub_tracks_are_grayed_for_a_file_of_one() {
	menu m;
	update_main_menu(m.handle, {.has_media = true});
	CHECK(GetMenuState(GetSubMenu(m.handle, 1), sub_track_position, MF_BYPOSITION) & MF_GRAYED);
	CHECK(m.state(command::next_sub_track) & MF_GRAYED);
	CHECK(m.state(command::previous_sub_track) & MF_GRAYED);
}

}

int main() {
	const test::test_case tests[] = {
		{"menus_come_in_order", menus_come_in_order},
		{"menus_without_items_are_grayed", menus_without_items_are_grayed},
		{"items_map_back_to_their_commands", items_map_back_to_their_commands},
		{"commands_without_an_item_map_to_nothing", commands_without_an_item_map_to_nothing},
		{"items_show_their_seconds_and_shortcut", items_show_their_seconds_and_shortcut},
		{"seek_items_follow_the_steps", seek_items_follow_the_steps},
		{"playback_items_are_grayed_without_media", playback_items_are_grayed_without_media},
		{"toggles_are_checked_by_the_state", toggles_are_checked_by_the_state},
		{"repeat_checks_its_mode", repeat_checks_its_mode},
		{"playlist_items_follow_the_playlist", playlist_items_follow_the_playlist},
		{"export_needs_a_file_with_audio", export_needs_a_file_with_audio},
		{"open_with_lists_the_handlers_with_the_playing_one_checked", open_with_lists_the_handlers_with_the_playing_one_checked},
		{"open_with_is_grayed_without_media", open_with_is_grayed_without_media},
		{"sub_track_lists_the_sub_tracks_with_the_playing_one_checked", sub_track_lists_the_sub_tracks_with_the_playing_one_checked},
		{"next_and_previous_sub_track_stop_at_the_ends", next_and_previous_sub_track_stop_at_the_ends},
		{"visualizer_lists_none_then_the_visualizers_with_the_chosen_one_checked", visualizer_lists_none_then_the_visualizers_with_the_chosen_one_checked},
		{"visualizer_is_grayed_without_visualizers", visualizer_is_grayed_without_visualizers},
		{"sub_tracks_are_grayed_for_a_file_of_one", sub_tracks_are_grayed_for_a_file_of_one},
	};
	return test::run_tests(tests);
}
