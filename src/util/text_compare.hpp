#pragma once

#include <string>
#include <string_view>

namespace tegu {

// Whether the texts are the same when upper and lower case letters count as the same, as Windows
// compares file names and paths
bool equal_ignoring_case(std::wstring_view a, std::wstring_view b);

// The text with the letters A to Z in lower case. Every other character, and so every byte of UTF-8
// text outside ASCII, stays as it is.
std::string ascii_lowercase(std::string_view text);

}
