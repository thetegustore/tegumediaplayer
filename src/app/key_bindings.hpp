#pragma once

#include "app/command.hpp"
#include "app/control_bar.hpp"
#include "settings/settings.hpp"

#include <optional>
#include <string>

#include <windows.h>

namespace tegu {

// The command a key press asks for, or none for a key the player doesn't use. With Ctrl held, a
// key without a Ctrl binding asks for its plain command. With the pointer on a control of the bar,
// a key without a binding there asks for its usual command.
std::optional<command> command_for_key(WPARAM key, bool ctrl, control_bar::area pointer);

// The control the mouse wheel changes with the pointer on the area. A control of the bar takes the
// wheel for itself, a blank part of the bar takes it for nothing, and off the bar the wheel does
// what the settings ask for over the video.
control_bar::area wheel_area(control_bar::area pointer, wheel_action over_video);

// The key that asks for the command, as menus show it, such as "Ctrl+O". Empty for a command no key
// asks for.
std::wstring shortcut_text(command c);

}
