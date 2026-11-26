// Times as the control bar and the media information show them

#include "util/time_text.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <cmath>

using namespace tegu;

namespace {

void minutes_and_seconds() {
	CHECK(format_time(245.9, false) == L"4:05");
	CHECK(format_time(3725, false) == L"62:05");
}

void hours_when_asked_for() {
	CHECK(format_time(3845, true) == L"1:04:05");
	CHECK(format_time(5, true) == L"0:00:05");
}

void unknown_and_negative_times() {
	CHECK(format_time(NAN, false) == L"--:--");
	CHECK(format_time(-3, false) == L"0:00");
}

}

int main() {
	const test::test_case tests[] = {
		{"minutes_and_seconds", minutes_and_seconds},
		{"hours_when_asked_for", hours_when_asked_for},
		{"unknown_and_negative_times", unknown_and_negative_times},
	};
	return test::run_tests(tests);
}
