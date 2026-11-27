#pragma once

#include "util/number_format.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tegu {

// Sizes, bitrates and numbers the user edits, as text for people to read in the player's words

// A size in bytes with a binary unit, then the exact count, such as "1.5 MB (1,572,864 bytes)"
std::wstring size_text(int64_t bytes);

// Bits per second in kilobits, such as "1,234 kb/s"
std::wstring bitrate_text(double bits_per_second);

// A number for the user to edit, with a dot as the decimal point, no grouping, and the fewest
// digits that read back as the same number, such as "1.25" or "3"
std::wstring editable_number_text(double value);

// A number the user typed as editable_number_text writes them, with any spaces around it, or nothing
// when the text is no finite number
std::optional<double> parse_editable_number(std::wstring_view text);

}
