// Comparing and lowercasing text

#include "util/text_compare.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

void letters_compare_equal_in_either_case() {
	CHECK(equal_ignoring_case(L"Song.FLAC", L"song.flac"));
	CHECK(equal_ignoring_case(L"Été", L"éTÉ"));
	CHECK(!equal_ignoring_case(L"song", L"songs"));
	CHECK(equal_ignoring_case(L"", L""));
}

void only_ascii_letters_go_to_lower_case() {
	CHECK(ascii_lowercase("TITLE Artist 42_x") == "title artist 42_x");

	// The bytes of UTF-8 text outside ASCII stay as they are
	CHECK(ascii_lowercase("\xC3\x89T\xC3\x89") == "\xC3\x89t\xC3\x89");
	CHECK(ascii_lowercase("").empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"letters_compare_equal_in_either_case", letters_compare_equal_in_either_case},
		{"only_ascii_letters_go_to_lower_case", only_ascii_letters_go_to_lower_case},
	};
	return test::run_tests(tests);
}
