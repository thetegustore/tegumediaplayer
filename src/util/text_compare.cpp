#include "util/text_compare.hpp"

#include <windows.h>

namespace tegu {

bool equal_ignoring_case(std::wstring_view a, std::wstring_view b) {
	return CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_EQUAL;
}

std::string ascii_lowercase(std::string_view text) {
	std::string result(text);
	for (char& c : result) {
		if (c >= 'A' && c <= 'Z')
			c = char(c - 'A' + 'a');
	}
	return result;
}

}
