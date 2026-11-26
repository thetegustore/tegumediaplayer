#pragma once

#include "app/command.hpp"

#include <optional>
#include <string>

#include <windows.h>

namespace tegu {

// The command a key press asks for, or none for a key the player doesn't use. With Ctrl held, a
// key without a Ctrl binding asks for its plain command. With the pointer on the volume meter, a
// key without a binding there asks for its usual command.
std::optional<command> command_for_key(WPARAM key, bool ctrl, bool over_volume);

// The key that asks for the command, as menus show it, such as "Ctrl+O". Empty for a command no key
// asks for.
std::wstring shortcut_text(command c);

}
