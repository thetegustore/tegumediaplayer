#include "util/line_ends.hpp"

namespace tegu {

std::wstring with_crlf(const std::wstring& text) {
	std::wstring out;
	out.reserve(text.size() + text.size() / 32);
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r'))
			out += L'\r';
		out += text[i];
	}
	return out;
}

}
