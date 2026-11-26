#include "util/ui_string.hpp"

#include <windows.h>

// The module this code is linked into, which holds the string table
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace tegu {

std::wstring_view ui_string(string_id id) {
	// A length of 0 asks for a pointer into the resource instead of a copy. The resource compiler's
	// /n option ends each string with a null, which counts in the length.
	const wchar_t* text = nullptr;
	int length = LoadStringW(reinterpret_cast<HINSTANCE>(&__ImageBase), id.value, reinterpret_cast<LPWSTR>(&text), 0);
	if (length <= 0 || !text)
		return L"";
	return {text, size_t(text[length - 1] == L'\0' ? length - 1 : length)};
}

}
