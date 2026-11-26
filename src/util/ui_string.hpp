#pragma once

// The text the player shows, from the string table in the program's resources. The string files in
// res/strings name each string, and the generated header ui_strings.hpp declares them as
// tegu::str::<file>::<name>.

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace tegu {

struct string_id {
	uint16_t value;
};

// The text of the string. Its data ends in a null, so it can go to Windows functions as it is.
std::wstring_view ui_string(string_id id);

// The text of the string with its {0}, {1} and so on replaced by the arguments. A text whose
// placeholders don't match the arguments comes back as it is.
template <typename... Args>
std::wstring format_ui_string(string_id id, const Args&... args) {
	std::wstring_view pattern = ui_string(id);
	try {
		return std::vformat(pattern, std::make_wformat_args(args...));
	} catch (const std::format_error&) {
		return std::wstring(pattern);
	}
}

}
