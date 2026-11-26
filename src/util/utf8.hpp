#pragma once

#include <string>
#include <string_view>

namespace tegu {

// Conversions between UTF-8 and the UTF-16 strings of the Windows API
std::string to_utf8(std::wstring_view text);
std::wstring from_utf8(std::string_view text);

// Text in a Windows code page, such as 932 for Shift-JIS, as UTF-16
std::wstring from_code_page(std::string_view text, unsigned code_page);

// Whether the bytes are valid UTF-8 text. Empty text is.
bool is_utf8(std::string_view text);

}
