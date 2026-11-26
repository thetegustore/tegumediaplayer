#include "app/key_bindings.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

namespace s = str::key_bindings;

struct key_binding {
	WPARAM key;
	bool ctrl;
	command action;
	string_id name; // of the key without Ctrl
	bool over_volume = false; // only while the pointer is on the volume meter
};

// A command with several keys shows the first in menus
constexpr key_binding bindings[] = {
	{VK_SPACE, false, command::toggle_pause, s::space},
	{VK_LEFT, false, command::seek_back, s::left},
	{VK_RIGHT, false, command::seek_forward, s::right},
	{VK_LEFT, true, command::seek_back_long, s::left},
	{VK_RIGHT, true, command::seek_forward_long, s::right},
	{VK_HOME, false, command::go_to_start, s::home},
	{VK_OEM_PERIOD, false, command::step_frame, s::period},
	{VK_OEM_COMMA, false, command::step_back_frame, s::comma},
	{VK_UP, false, command::volume_up, s::up},
	{VK_DOWN, false, command::volume_down, s::down},
	{VK_RIGHT, false, command::volume_up_fine, s::right, true},
	{VK_LEFT, false, command::volume_down_fine, s::left, true},
	{'M', false, command::toggle_mute, s::m},
	{'L', false, command::cycle_repeat, s::l},
	{'S', false, command::toggle_shuffle, s::s},
	{'N', false, command::next_item, s::n},
	{'P', false, command::previous_item, s::p},
	{'L', true, command::toggle_playlist, s::l},
	{'S', true, command::save_playlist, s::s},
	{VK_NEXT, false, command::next_sub_track, s::page_down},
	{VK_PRIOR, false, command::previous_sub_track, s::page_up},
	{'A', false, command::next_audio_track, s::a},
	{'F', false, command::toggle_fullscreen, s::f},
	{VK_ESCAPE, false, command::leave_fullscreen, s::esc},
	{'O', true, command::open, s::o},
	{'I', true, command::media_info, s::i},
	{'J', true, command::codec_info, s::j},
};

const key_binding* find_binding(WPARAM key, bool ctrl, bool over_volume) {
	for (const key_binding& b : bindings) {
		if (b.key == key && b.ctrl == ctrl && b.over_volume == over_volume)
			return &b;
	}
	return nullptr;
}

}

std::optional<command> command_for_key(WPARAM key, bool ctrl, bool over_volume) {
	// The most specific binding wins: Ctrl first, then the pointer's place
	for (bool c : {ctrl, false}) {
		for (bool v : {over_volume, false}) {
			if (const key_binding* b = find_binding(key, c, v))
				return b->action;
		}
	}
	return std::nullopt;
}

std::wstring shortcut_text(command c) {
	for (const key_binding& b : bindings) {
		if (b.action != c)
			continue;
		std::wstring_view name = ui_string(b.name);
		return b.ctrl ? format_ui_string(s::with_ctrl, name) : std::wstring(name);
	}
	return {};
}

}
