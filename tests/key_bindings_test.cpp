// Which keys ask for which commands, the keys that ask for nothing, and what the mouse wheel changes

#include "app/key_bindings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"

using namespace tegu;
using area = control_bar::area;

namespace {

constexpr area off_bar = area::off_bar;

void bound_keys_ask_for_their_commands() {
	CHECK(command_for_key(VK_SPACE, false, off_bar) == command::toggle_pause);
	CHECK(command_for_key(VK_LEFT, false, off_bar) == command::seek_back);
	CHECK(command_for_key(VK_RIGHT, true, off_bar) == command::seek_forward_long);
	CHECK(command_for_key(VK_UP, false, off_bar) == command::volume_up);
	CHECK(command_for_key(VK_ESCAPE, false, off_bar) == command::leave_fullscreen);
	CHECK(command_for_key('O', true, off_bar) == command::open);
	CHECK(command_for_key('I', true, off_bar) == command::media_info);
	CHECK(command_for_key('J', true, off_bar) == command::codec_info);
	CHECK(command_for_key(VK_NEXT, false, off_bar) == command::next_sub_track);
	CHECK(command_for_key(VK_PRIOR, false, off_bar) == command::previous_sub_track);
	CHECK(command_for_key('L', false, off_bar) == command::cycle_repeat);
	CHECK(command_for_key('S', false, off_bar) == command::toggle_shuffle);
	CHECK(command_for_key('N', false, off_bar) == command::next_item);
	CHECK(command_for_key('P', false, off_bar) == command::previous_item);
	CHECK(command_for_key('L', true, off_bar) == command::toggle_playlist);
	CHECK(command_for_key('S', true, off_bar) == command::save_playlist);
}

void ctrl_keeps_keys_without_a_ctrl_binding() {
	CHECK(command_for_key(VK_SPACE, true, off_bar) == command::toggle_pause);
	CHECK(command_for_key('M', true, off_bar) == command::toggle_mute);
}

void ctrl_bindings_need_ctrl() {
	CHECK(!command_for_key('O', false, off_bar));
	CHECK(!command_for_key('I', false, off_bar));
	CHECK(!command_for_key('J', false, off_bar));
}

void left_and_right_change_the_volume_over_the_meter() {
	CHECK(command_for_key(VK_LEFT, false, area::volume) == command::volume_down_fine);
	CHECK(command_for_key(VK_RIGHT, false, area::volume) == command::volume_up_fine);
}

void arrows_seek_over_the_seek_bar() {
	CHECK(command_for_key(VK_LEFT, false, area::seek) == command::seek_back);
	CHECK(command_for_key(VK_RIGHT, false, area::seek) == command::seek_forward);
	CHECK(command_for_key(VK_DOWN, false, area::seek) == command::seek_back);
	CHECK(command_for_key(VK_UP, false, area::seek) == command::seek_forward);
}

void arrows_change_the_speed_over_the_speed_slider() {
	CHECK(command_for_key(VK_LEFT, false, area::speed) == command::speed_down);
	CHECK(command_for_key(VK_DOWN, false, area::speed) == command::speed_down);
	CHECK(command_for_key(VK_RIGHT, false, area::speed) == command::speed_up);
	CHECK(command_for_key(VK_UP, false, area::speed) == command::speed_up);
}

void other_keys_keep_their_commands_over_the_controls() {
	CHECK(command_for_key(VK_SPACE, false, area::volume) == command::toggle_pause);
	CHECK(command_for_key(VK_UP, false, area::volume) == command::volume_up);
	CHECK(command_for_key(VK_LEFT, true, area::volume) == command::seek_back_long);
	CHECK(command_for_key(VK_SPACE, false, area::seek) == command::toggle_pause);
	CHECK(command_for_key('M', false, area::speed) == command::toggle_mute);
	CHECK(!command_for_key('Q', false, area::volume));
	CHECK(!command_for_key('Q', false, area::speed));
}

void keys_keep_their_commands_on_blank_parts_of_the_bar() {
	CHECK(command_for_key(VK_LEFT, false, area::blank) == command::seek_back);
	CHECK(command_for_key(VK_UP, false, area::blank) == command::volume_up);
}

void the_wheel_does_what_the_settings_ask_over_the_video() {
	CHECK(wheel_area(off_bar, wheel_action::volume) == area::volume);
	CHECK(wheel_area(off_bar, wheel_action::seek) == area::seek);
}

void the_bars_controls_take_the_wheel_for_themselves() {
	for (wheel_action over_video : {wheel_action::volume, wheel_action::seek}) {
		CHECK(wheel_area(area::seek, over_video) == area::seek);
		CHECK(wheel_area(area::speed, over_video) == area::speed);
		CHECK(wheel_area(area::volume, over_video) == area::volume);
	}
}

void blank_parts_of_the_bar_take_the_wheel_for_nothing() {
	CHECK(wheel_area(area::blank, wheel_action::volume) == area::blank);
	CHECK(wheel_area(area::blank, wheel_action::seek) == area::blank);
}

void other_keys_ask_for_nothing() {
	CHECK(!command_for_key('Q', false, off_bar));
	CHECK(!command_for_key(VK_RETURN, false, off_bar));
	CHECK(!command_for_key(VK_F1, true, off_bar));
}

void shortcut_text_names_the_key() {
	namespace s = str::key_bindings;
	CHECK(shortcut_text(command::open) == format_ui_string(s::with_ctrl, ui_string(s::o)));
	CHECK(shortcut_text(command::seek_back_long) == format_ui_string(s::with_ctrl, ui_string(s::left)));
	CHECK(shortcut_text(command::toggle_pause) == ui_string(s::space));
	CHECK(shortcut_text(command::seek_back) == ui_string(s::left));
	CHECK(shortcut_text(command::options).empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"bound_keys_ask_for_their_commands", bound_keys_ask_for_their_commands},
		{"ctrl_keeps_keys_without_a_ctrl_binding", ctrl_keeps_keys_without_a_ctrl_binding},
		{"ctrl_bindings_need_ctrl", ctrl_bindings_need_ctrl},
		{"left_and_right_change_the_volume_over_the_meter", left_and_right_change_the_volume_over_the_meter},
		{"arrows_seek_over_the_seek_bar", arrows_seek_over_the_seek_bar},
		{"arrows_change_the_speed_over_the_speed_slider", arrows_change_the_speed_over_the_speed_slider},
		{"other_keys_keep_their_commands_over_the_controls", other_keys_keep_their_commands_over_the_controls},
		{"keys_keep_their_commands_on_blank_parts_of_the_bar", keys_keep_their_commands_on_blank_parts_of_the_bar},
		{"the_wheel_does_what_the_settings_ask_over_the_video", the_wheel_does_what_the_settings_ask_over_the_video},
		{"the_bars_controls_take_the_wheel_for_themselves", the_bars_controls_take_the_wheel_for_themselves},
		{"blank_parts_of_the_bar_take_the_wheel_for_nothing", blank_parts_of_the_bar_take_the_wheel_for_nothing},
		{"other_keys_ask_for_nothing", other_keys_ask_for_nothing},
		{"shortcut_text_names_the_key", shortcut_text_names_the_key},
	};
	return test::run_tests(tests);
}
