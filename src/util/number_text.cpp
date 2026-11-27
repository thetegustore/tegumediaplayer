#include "util/number_text.hpp"

#include "ui_strings.hpp"

#include <charconv>
#include <cmath>
#include <iterator>

namespace tegu {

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
