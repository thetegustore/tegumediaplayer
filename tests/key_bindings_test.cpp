// Which keys ask for which commands, and the keys that ask for nothing

#include "app/key_bindings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"

using namespace tegu;

namespace {

void bound_keys_ask_for_their_commands() {
	CHECK(command_for_key(VK_SPACE, false, false) == command::toggle_pause);
	CHECK(command_for_key(VK_LEFT, false, false) == command::seek_back);
	CHECK(command_for_key(VK_RIGHT, true, false) == command::seek_forward_long);
	CHECK(command_for_key(VK_ESCAPE, false, false) == command::leave_fullscreen);
	CHECK(command_for_key('O', true, false) == command::open);
	CHECK(command_for_key('I', true, false) == command::media_info);
	CHECK(command_for_key('J', true, false) == command::codec_info);
	CHECK(command_for_key(VK_NEXT, false, false) == command::next_sub_track);
	CHECK(command_for_key(VK_PRIOR, false, false) == command::previous_sub_track);
	CHECK(command_for_key('L', false, false) == command::cycle_repeat);
	CHECK(command_for_key('S', false, false) == command::toggle_shuffle);
	CHECK(command_for_key('N', false, false) == command::next_item);
	CHECK(command_for_key('P', false, false) == command::previous_item);
	CHECK(command_for_key('L', true, false) == command::toggle_playlist);
	CHECK(command_for_key('S', true, false) == command::save_playlist);
}

void ctrl_keeps_keys_without_a_ctrl_binding() {
	CHECK(command_for_key(VK_SPACE, true, false) == command::toggle_pause);
	CHECK(command_for_key('M', true, false) == command::toggle_mute);
}

void ctrl_bindings_need_ctrl() {
	CHECK(!command_for_key('O', false, false));
	CHECK(!command_for_key('I', false, false));
	CHECK(!command_for_key('J', false, false));
}

void left_and_right_change_the_volume_over_the_meter() {
	CHECK(command_for_key(VK_LEFT, false, true) == command::volume_down_fine);
	CHECK(command_for_key(VK_RIGHT, false, true) == command::volume_up_fine);
}

void other_keys_keep_their_commands_over_the_meter() {
	CHECK(command_for_key(VK_SPACE, false, true) == command::toggle_pause);
	CHECK(command_for_key(VK_UP, false, true) == command::volume_up);
	CHECK(command_for_key(VK_LEFT, true, true) == command::seek_back_long);
	CHECK(!command_for_key('Q', false, true));
}

void other_keys_ask_for_nothing() {
	CHECK(!command_for_key('Q', false, false));
	CHECK(!command_for_key(VK_RETURN, false, false));
	CHECK(!command_for_key(VK_F1, true, false));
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
		{"other_keys_keep_their_commands_over_the_meter", other_keys_keep_their_commands_over_the_meter},
		{"other_keys_ask_for_nothing", other_keys_ask_for_nothing},
		{"shortcut_text_names_the_key", shortcut_text_names_the_key},
	};
	return test::run_tests(tests);
}
