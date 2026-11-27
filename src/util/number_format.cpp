#include "util/number_format.hpp"

#include <format>
#include <locale>

namespace tegu {

namespace {

const std::locale& user_locale() {
	static const std::locale locale("");
	return locale;
}

}

std::wstring count_text(int64_t count) {
	return std::format(user_locale(), L"{:L}", count);
}

std::wstring decimal_text(double value, int decimals) {
	std::wstring text = std::format(user_locale(), L"{:.{}Lf}", value, decimals);
	if (decimals <= 0)
		return text;
	wchar_t point = std::use_facet<std::numpunct<wchar_t>>(user_locale()).decimal_point();
	size_t end = text.find_last_not_of(L'0');
	if (text[end] == point)
		end--;
	return text.substr(0, end + 1);
}

}
