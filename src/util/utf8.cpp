#include "util/utf8.hpp"

#include <windows.h>

namespace tegu {

std::string to_utf8(std::wstring_view text) {
	if (text.empty())
		return {};
	int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
	std::string out(size_t(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), size, nullptr, nullptr);
	return out;
}

std::wstring from_utf8(std::string_view text) {
	return from_code_page(text, CP_UTF8);
}

std::wstring from_code_page(std::string_view text, unsigned code_page) {
	if (text.empty())
		return {};
	int size = MultiByteToWideChar(code_page, 0, text.data(), int(text.size()), nullptr, 0);
	std::wstring out(size_t(size), L'\0');
	MultiByteToWideChar(code_page, 0, text.data(), int(text.size()), out.data(), size);
	return out;
}

bool is_utf8(std::string_view text) {
	return text.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0) > 0;
}

}
