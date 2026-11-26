// Remembering where files stopped, for starting them there again

#include "settings/app_state.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <cmath>

using namespace tegu;

namespace {

void stopped_file_resumes_at_the_whole_second() {
	app_state state;
	remember_position(state, L"C:\\a.mkv", 75.9, 600);
	CHECK(resume_position(state, L"C:\\a.mkv") == 75);
	CHECK(resume_position(state, L"C:\\b.mkv") == 0);
}

void paths_match_without_case() {
	app_state state;
	remember_position(state, L"C:\\Videos\\A.mkv", 75, 600);
	CHECK(resume_position(state, L"c:\\videos\\a.MKV") == 75);
	remember_position(state, L"c:\\videos\\a.mkv", 90, 600);
	CHECK(state.positions.size() == 1 && state.positions[0].seconds == 90);
}

void stopping_near_either_end_forgets_the_file() {
	app_state state;
	remember_position(state, L"a.mkv", 75, 600);
	remember_position(state, L"a.mkv", resume_margin - 1, 600);
	CHECK(resume_position(state, L"a.mkv") == 0);
	remember_position(state, L"a.mkv", 75, 600);
	remember_position(state, L"a.mkv", 600 - resume_margin + 1, 600);
	CHECK(resume_position(state, L"a.mkv") == 0);
	remember_position(state, L"a.mkv", NAN, 600);
	CHECK(state.positions.empty());
}

void unknown_length_counts_only_the_start() {
	app_state state;
	remember_position(state, L"stream.ts", 5000, NAN);
	CHECK(resume_position(state, L"stream.ts") == 5000);
}

void latest_file_comes_first_and_the_oldest_drop() {
	app_state state;
	for (size_t i = 0; i < max_positions + 5; i++)
		remember_position(state, std::to_wstring(i) + L".mkv", 60, 600);
	CHECK(state.positions.size() == max_positions);
	CHECK(state.positions.front().path == std::to_wstring(max_positions + 4) + L".mkv");
	CHECK(resume_position(state, L"4.mkv") == 0);
	CHECK(resume_position(state, L"5.mkv") == 60);
}

}

int main() {
	const test::test_case tests[] = {
		{"stopped_file_resumes_at_the_whole_second", stopped_file_resumes_at_the_whole_second},
		{"paths_match_without_case", paths_match_without_case},
		{"stopping_near_either_end_forgets_the_file", stopping_near_either_end_forgets_the_file},
		{"unknown_length_counts_only_the_start", unknown_length_counts_only_the_start},
		{"latest_file_comes_first_and_the_oldest_drop", latest_file_comes_first_and_the_oldest_drop},
	};
	return test::run_tests(tests);
}
