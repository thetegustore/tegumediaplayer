#pragma once

#include <string>

namespace tegu {

// The text with each bare LF turned into CR LF, the line end edit controls break lines at
std::wstring with_crlf(const std::wstring& text);

}
