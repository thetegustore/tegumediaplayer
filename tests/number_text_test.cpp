// Numbers as text. In text for reading, the digits group and the decimal point show as the user's
// locale has them, so the expected text is built with the locale's own marks.

#include "util/number_text.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"

#include <cwctype>
#include <locale>

using namespace tegu;

namespace {

const wchar_t point = std::use_facet<std::numpunct<wchar_t>>(std::locale("")).decimal_point();

std::wstring digits(const std::wstring& text) {
	std::wstring out;
	for (wchar_t c : text) {
		if (std::iswdigit(c))
			out += c;
	}
	return out;
}

void counts_keep_every_digit() {
	CHECK(count_text(0) == L"0");
	CHECK(count_text(999) == L"999");
	CHECK(digits(count_text(1234567)) == L"1234567");
}

void decimals_drop_trailing_zeros() {
	CHECK(decimal_text(25, 3) == L"25");
	CHECK(decimal_text(24000.0 / 1001, 3) == std::wstring(L"23") + point + L"976");
	CHECK(decimal_text(0.5, 3) == std::wstring(L"0") + point + L"5");
	CHECK(decimal_text(2.4, 0) == L"2");
}

void sizes_use_binary_units_with_the_exact_count() {
	namespace s = str::number_text;
	CHECK(size_text(1) == format_ui_string(s::one_byte, std::wstring(L"1")));
	CHECK(digits(size_text(1023)) == L"1023" && size_text(1023) == format_ui_string(s::bytes, count_text(1023)));
	std::wstring mb = size_text(1572864);
	CHECK(mb == format_ui_string(s::scaled_size, format_ui_string(s::megabytes, std::wstring(L"1") + point + L"5"), format_ui_string(s::bytes, count_text(1572864))));
	CHECK(size_text(int64_t(3) << 40).starts_with(format_ui_string(s::terabytes, std::wstring(L"3"))));
}

void bitrates_are_in_kilobits() {
	CHECK(bitrate_text(77'400) == format_ui_string(str::number_text::kilobits_per_second, std::wstring(L"77")));
	CHECK(digits(bitrate_text(12'345'600)) == L"12346");
}

void editable_numbers_read_back_as_the_same_number() {
	CHECK(editable_number_text(3) == L"3");
	CHECK(editable_number_text(1.25) == L"1.25");
	CHECK(editable_number_text(0.1) == L"0.1");
	for (double value : {1.0594630943592953, 1e-7, 12345678.9})
		CHECK(parse_editable_number(editable_number_text(value)) == value);
}

void editable_numbers_take_spaces_around_them_and_nothing_else() {
	CHECK(parse_editable_number(L" 7.5 ") == 7.5);
	CHECK(parse_editable_number(L"-2") == -2);
	CHECK(!parse_editable_number(L""));
	CHECK(!parse_editable_number(L"  "));
	CHECK(!parse_editable_number(L"1.5x"));
	CHECK(!parse_editable_number(L"1,5"));
	CHECK(!parse_editable_number(L"inf"));
	CHECK(!parse_editable_number(L"nan"));
	CHECK(!parse_editable_number(L"\U000000BD"));
}

}

int main() {
	const test::test_case tests[] = {
		{"counts_keep_every_digit", counts_keep_every_digit},
		{"decimals_drop_trailing_zeros", decimals_drop_trailing_zeros},
		{"sizes_use_binary_units_with_the_exact_count", sizes_use_binary_units_with_the_exact_count},
		{"bitrates_are_in_kilobits", bitrates_are_in_kilobits},
		{"editable_numbers_read_back_as_the_same_number", editable_numbers_read_back_as_the_same_number},
		{"editable_numbers_take_spaces_around_them_and_nothing_else", editable_numbers_take_spaces_around_them_and_nothing_else},
	};
	return test::run_tests(tests);
}
