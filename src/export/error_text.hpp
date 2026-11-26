#pragma once

#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <string>

namespace tegu {

// A message of the string table with the detail in it, as the UTF-8 text an export reports its
// failures in
inline std::string error_text(string_id id, const std::string& detail) {
	return to_utf8(format_ui_string(id, from_utf8(detail)));
}

}
