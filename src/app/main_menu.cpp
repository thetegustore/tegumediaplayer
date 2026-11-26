#include "app/main_menu.hpp"

#include "app/key_bindings.hpp"
#include "ui_strings.hpp"

#include <string>

namespace tegu {

namespace {

namespace s = str::main_menu;

constexpr UINT first_menu_id = 100;

// A menu of names that update_main_menu() fills, such as the handlers of Open with. The menu's own
// item has an id too, so it can be found.
struct list_menu {
	UINT menu_id;
	UINT first_id; // of the items, one after another
	size_t max_items;
};
constexpr list_menu open_with_list = {900, 1000, 100};
constexpr list_menu sub_track_list = {901, 2000, 1000};
constexpr list_menu visualizer_list = {902, 3000, 100}; // None, then the visualizers

// The menu bar from left to right. A menu entry starts a menu, and the items, separators and
// submenus after it fill that menu. The items between a submenu entry and the end of the submenu
// fill the submenu.
struct entry {
	enum kind_t { menu, item, separator, open_with, sub_tracks, visualizers, submenu, end_submenu } kind;
	string_id text = {}; // for an item, with {0} for the seconds of a seek
	command action = {};
	bool needs_media = false;
	enum step_t { no_step, short_step, long_step } step = no_step;
	bool radio = false; // checked with a dot, as one of the choices of its submenu
};

constexpr entry entries[] = {
	{entry::menu, s::media_menu},
	{entry::item, s::open, command::open},
	{entry::item, s::add_to_playlist, command::add_to_playlist},
	{entry::open_with, s::open_with},
	{entry::separator},
	{entry::item, s::save_playlist, command::save_playlist},
	{entry::item, s::export_audio, command::export_audio},
	{entry::separator},
	{entry::item, s::exit, command::exit},

	{entry::menu, s::playback_menu},
	{entry::item, s::play_pause, command::toggle_pause, true},
	{entry::separator},
	{entry::item, s::next_file, command::next_item},
	{entry::item, s::previous_file, command::previous_item},
	{entry::separator},
	{entry::item, s::back_short, command::seek_back, true, entry::short_step},
	{entry::item, s::forward_short, command::seek_forward, true, entry::short_step},
	{entry::item, s::back_long, command::seek_back_long, true, entry::long_step},
	{entry::item, s::forward_long, command::seek_forward_long, true, entry::long_step},
	{entry::item, s::go_to_start, command::go_to_start, true},
	{entry::separator},
	{entry::sub_tracks, s::sub_track},
	{entry::item, s::next_sub_track, command::next_sub_track, true},
	{entry::item, s::previous_sub_track, command::previous_sub_track, true},
	{entry::separator},
	{entry::item, s::next_frame, command::step_frame, true},
	{entry::item, s::previous_frame, command::step_back_frame, true},
	{entry::separator},
	{entry::submenu, s::repeat},
	{entry::item, s::repeat_off, command::repeat_off, false, entry::no_step, true},
	{entry::item, s::repeat_playlist, command::repeat_playlist, false, entry::no_step, true},
	{entry::item, s::repeat_file, command::repeat_file, false, entry::no_step, true},
	{entry::end_submenu},
	{entry::item, s::shuffle, command::toggle_shuffle},

	{entry::menu, s::audio_menu},
	{entry::item, s::volume_up, command::volume_up},
	{entry::item, s::volume_down, command::volume_down},
	{entry::item, s::mute, command::toggle_mute},
	{entry::separator},
	{entry::item, s::next_audio_track, command::next_audio_track, true},
	{entry::separator},
	{entry::visualizers, s::visualizer},

	{entry::menu, s::video_menu},
	{entry::item, s::fullscreen, command::toggle_fullscreen},

	{entry::menu, s::subtitle_menu},

	{entry::menu, s::tools_menu},
	{entry::item, s::media_information, command::media_info},
	{entry::item, s::codec_information, command::codec_info},
	{entry::separator},
	{entry::item, s::options, command::options},

	{entry::menu, s::view_menu},
	{entry::item, s::playlist, command::toggle_playlist},

	{entry::menu, s::help_menu},
	{entry::item, s::check_for_updates, command::check_for_updates},
	{entry::item, s::about, command::about},
};

std::wstring item_text(const entry& e, const menu_state& state) {
	std::wstring text(ui_string(e.text));
	if (e.step != entry::no_step) {
		int seconds = e.step == entry::short_step ? state.seek_step : state.seek_step_long;
		text = format_ui_string(e.text, seconds);
	}
	std::wstring shortcut = shortcut_text(e.action);
	if (!shortcut.empty())
		text.append(L"\t").append(shortcut);
	return text;
}

// Fills a list menu with the names again, checks the current one, and grays the menu while it can't
// be used
void update_list_menu(HMENU bar, const list_menu& list, const std::vector<std::wstring>& names, int current, bool usable) {
	MENUITEMINFOW info = {sizeof(info), MIIM_SUBMENU};
	if (!GetMenuItemInfoW(bar, list.menu_id, FALSE, &info) || !info.hSubMenu)
		return;
	while (GetMenuItemCount(info.hSubMenu) > 0)
		DeleteMenu(info.hSubMenu, 0, MF_BYPOSITION);
	for (size_t i = 0; i < names.size() && i < list.max_items; i++) {
		UINT flags = MF_STRING | (int(i) == current ? MF_CHECKED : MF_UNCHECKED);
		AppendMenuW(info.hSubMenu, flags, list.first_id + UINT(i), names[i].c_str());
	}
	EnableMenuItem(bar, list.menu_id, MF_BYCOMMAND | (usable && !names.empty() ? MF_ENABLED : MF_GRAYED));
}

std::optional<size_t> list_index(const list_menu& list, UINT id) {
	if (id < list.first_id || id >= list.first_id + list.max_items)
		return std::nullopt;
	return size_t(id - list.first_id);
}

}

HMENU create_main_menu(const menu_state& state) {
	HMENU bar = CreateMenu();
	HMENU popup = nullptr;
	HMENU submenu = nullptr; // while entries fill a submenu of the popup
	for (const entry& e : entries) {
		HMENU target = submenu ? submenu : popup;
		switch (e.kind) {
		case entry::menu:
			popup = CreatePopupMenu();
			AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(popup), ui_string(e.text).data());
			// A menu with nothing in it yet is grayed. The entries after it fill it.
			EnableMenuItem(bar, UINT(GetMenuItemCount(bar) - 1), MF_BYPOSITION | MF_GRAYED);
			break;
		case entry::item:
			AppendMenuW(target, MF_STRING, menu_id(e.action), item_text(e, state).c_str());
			if (e.radio) {
				MENUITEMINFOW info = {sizeof(info), MIIM_FTYPE};
				info.fType = MFT_RADIOCHECK;
				SetMenuItemInfoW(target, menu_id(e.action), FALSE, &info);
			}
			EnableMenuItem(bar, UINT(GetMenuItemCount(bar) - 1), MF_BYPOSITION | MF_ENABLED);
			break;
		case entry::separator:
			AppendMenuW(target, MF_SEPARATOR, 0, nullptr);
			break;
		case entry::submenu:
			submenu = CreatePopupMenu();
			AppendMenuW(popup, MF_POPUP, reinterpret_cast<UINT_PTR>(submenu), ui_string(e.text).data());
			break;
		case entry::end_submenu:
			submenu = nullptr;
			break;
		case entry::open_with:
		case entry::sub_tracks:
		case entry::visualizers: {
			HMENU list = CreatePopupMenu();
			AppendMenuW(popup, MF_POPUP, reinterpret_cast<UINT_PTR>(list), ui_string(e.text).data());
			MENUITEMINFOW info = {sizeof(info), MIIM_ID};
			info.wID = e.kind == entry::open_with ? open_with_list.menu_id : e.kind == entry::sub_tracks ? sub_track_list.menu_id : visualizer_list.menu_id;
			SetMenuItemInfoW(popup, UINT(GetMenuItemCount(popup) - 1), TRUE, &info);
			break;
		}
		}
	}
	update_main_menu(bar, state);
	return bar;
}

void update_main_menu(HMENU menu, const menu_state& state) {
	bool has_sub_tracks = state.has_media && state.sub_tracks.size() > 1;
	for (const entry& e : entries) {
		if (e.kind != entry::item)
			continue;
		UINT id = menu_id(e.action);
		bool usable = !e.needs_media || state.has_media;
		if (e.action == command::next_sub_track)
			usable = has_sub_tracks && state.current_sub_track + 1 < int(state.sub_tracks.size());
		if (e.action == command::previous_sub_track)
			usable = has_sub_tracks && state.current_sub_track > 0;
		if (e.action == command::next_item)
			usable = state.has_next_item;
		if (e.action == command::previous_item)
			usable = state.has_previous_item;
		if (e.action == command::save_playlist)
			usable = state.has_items;
		if (e.action == command::export_audio)
			usable = state.has_audio;
		EnableMenuItem(menu, id, MF_BYCOMMAND | (usable ? MF_ENABLED : MF_GRAYED));
		if (e.step != entry::no_step) {
			std::wstring text = item_text(e, state);
			MENUITEMINFOW info = {sizeof(info), MIIM_STRING};
			info.dwTypeData = text.data();
			SetMenuItemInfoW(menu, id, FALSE, &info);
		}

		bool checked = false;
		switch (e.action) {
		case command::toggle_mute:
			checked = state.muted;
			break;
		case command::repeat_off:
			checked = state.repeat == repeat_mode::off;
			break;
		case command::repeat_playlist:
			checked = state.repeat == repeat_mode::playlist;
			break;
		case command::repeat_file:
			checked = state.repeat == repeat_mode::file;
			break;
		case command::toggle_shuffle:
			checked = state.shuffle;
			break;
		case command::toggle_fullscreen:
			checked = state.fullscreen;
			break;
		case command::toggle_playlist:
			checked = state.playlist_shown;
			break;
		default:
			continue;
		}
		CheckMenuItem(menu, id, MF_BYCOMMAND | (checked ? MF_CHECKED : MF_UNCHECKED));
	}

	update_list_menu(menu, open_with_list, state.handlers, state.current_handler, state.has_media);
	update_list_menu(menu, sub_track_list, state.sub_tracks, state.current_sub_track, has_sub_tracks);

	std::vector<std::wstring> visualizers = {std::wstring(ui_string(s::no_visualizer))};
	visualizers.insert(visualizers.end(), state.visualizers.begin(), state.visualizers.end());
	update_list_menu(menu, visualizer_list, visualizers, state.current_visualizer + 1, !state.visualizers.empty());
}

std::optional<size_t> open_with_index(UINT id) {
	return list_index(open_with_list, id);
}

std::optional<size_t> sub_track_index(UINT id) {
	return list_index(sub_track_list, id);
}

std::optional<int> visualizer_index(UINT id) {
	std::optional<size_t> index = list_index(visualizer_list, id);
	if (!index)
		return std::nullopt;
	return int(*index) - 1;
}

UINT menu_id(command c) {
	return first_menu_id + UINT(c);
}

std::optional<command> command_for_menu_id(UINT id) {
	for (const entry& e : entries) {
		if (e.kind == entry::item && menu_id(e.action) == id)
			return e.action;
	}
	return std::nullopt;
}

}
