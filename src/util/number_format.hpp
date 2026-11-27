#pragma once

#include <cstdint>
#include <string>

namespace tegu {

// Numbers as text for people to read, with digits grouped and the decimal point as the user's locale
// writes them. These need no text of the player's own, so plugins build them in too.

// A count, such as "1,234,567"
std::wstring count_text(int64_t count);

// A number with up to the given count of decimals, without trailing zeros, such as "23.976" or "25"
std::wstring decimal_text(double value, int decimals);

}
