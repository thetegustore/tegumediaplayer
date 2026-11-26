// Reading the strings the player shows from the string table in the program's resources

#include "test_strings.hpp"
#include "ui_strings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

// The text matches the string file, and its data ends in a null for Windows functions
void reads_a_string() {
	std::wstring_view text = ui_string(str::plugins_page::title);
	CHECK(text == L"Plugins");
	CHECK(text.data()[text.size()] == L'\0');
}

void a_missing_string_is_empty() {
	CHECK(ui_string(string_id{0xFFFF}).empty());
}

void formats_its_arguments() {
	CHECK(format_ui_string(str::test::two_arguments, L"one", 2) == L"one then 2, and {braces}");
}

// A text whose placeholders don't fit the arguments shows as it is, instead of failing
void a_wrong_placeholder_shows_the_text() {
	CHECK(format_ui_string(str::test::two_arguments, L"one") == L"{0} then {1}, and {{braces}}");
}

void keeps_characters_the_resource_compiler_escapes() {
	CHECK(ui_string(str::test::escapes) == L"\"quoted\" C:\\folder\nnext line\t\U000000E9");
}

}

int main() {
	const test::test_case tests[] = {
		{"reads_a_string", reads_a_string},
		{"a_missing_string_is_empty", a_missing_string_is_empty},
		{"formats_its_arguments", formats_its_arguments},
		{"a_wrong_placeholder_shows_the_text", a_wrong_placeholder_shows_the_text},
		{"keeps_characters_the_resource_compiler_escapes", keeps_characters_the_resource_compiler_escapes},
	};
	return test::run_tests(tests);
}
