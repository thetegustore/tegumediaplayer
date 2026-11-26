#include "util/number_text.hpp"

#include "ui_strings.hpp"

#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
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

std::wstring size_text(int64_t bytes) {
	namespace s = str::number_text;
	constexpr string_id units[] = {s::kilobytes, s::megabytes, s::gigabytes, s::terabytes};
	std::wstring exact = format_ui_string(bytes == 1 ? s::one_byte : s::bytes, count_text(bytes));
	if (bytes < 1024)
		return exact;
	double scaled = double(bytes);
	size_t unit = 0;
	for (scaled /= 1024; scaled >= 1024 && unit + 1 < std::size(units); scaled /= 1024)
		unit++;
	return format_ui_string(s::scaled_size, format_ui_string(units[unit], decimal_text(scaled, 1)), exact);
}

std::wstring bitrate_text(double bits_per_second) {
	return format_ui_string(str::number_text::kilobits_per_second, count_text(std::llround(bits_per_second / 1000)));
}

std::wstring editable_number_text(double value) {
	char text[32];
	auto [end, ec] = std::to_chars(text, text + sizeof(text), value);
	return std::wstring(text, end);
}

std::optional<double> parse_editable_number(std::wstring_view text) {
	size_t first = text.find_first_not_of(L' ');
	size_t last = text.find_last_not_of(L' ');
	if (first == std::wstring_view::npos)
		return std::nullopt;
	std::string narrow;
	for (wchar_t c : text.substr(first, last - first + 1)) {
		if (c > 0x7F)
			return std::nullopt;
		narrow += char(c);
	}
	double value = 0;
	auto [end, ec] = std::from_chars(narrow.data(), narrow.data() + narrow.size(), value);
	if (ec != std::errc() || end != narrow.data() + narrow.size() || !std::isfinite(value))
		return std::nullopt;
	return value;
}

}
