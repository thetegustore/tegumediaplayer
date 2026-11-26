// Volume steps that land on multiples of the step, and the percent the control bar shows

#include "app/volume_steps.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

int step_percent(int percent, int step, int steps) {
	return volume_percent(step_volume(float(percent) / 100, step, steps));
}

void percent_rounds_to_whole_numbers() {
	CHECK(volume_percent(0.654f) == 65);
	CHECK(volume_percent(0.656f) == 66);
	CHECK(volume_percent(1.5f) == 150);
	CHECK(volume_percent(-0.2f) == 0);
}

void steps_from_a_multiple_move_a_whole_step() {
	CHECK(step_percent(65, 5, 1) == 70);
	CHECK(step_percent(65, 5, -1) == 60);
	CHECK(step_percent(65, 5, 3) == 80);
	CHECK(step_percent(65, 5, -2) == 55);
}

void steps_between_multiples_land_on_the_next_one() {
	CHECK(step_percent(63, 5, 1) == 65);
	CHECK(step_percent(63, 5, -1) == 60);
	CHECK(step_percent(63, 5, 2) == 70);
	CHECK(step_percent(67, 5, -2) == 60);
}

void steps_of_one_percent() {
	CHECK(step_percent(63, 1, 1) == 64);
	CHECK(step_percent(63, 1, -1) == 62);
}

void steps_go_past_100_and_stop_at_0() {
	CHECK(step_percent(100, 5, 1) == 105);
	CHECK(step_percent(395, 5, 2) == 405);
	CHECK(step_percent(3, 5, -1) == 0);
	CHECK(step_percent(5, 5, -4) == 0);
}

void no_steps_keep_the_volume() {
	CHECK(step_volume(0.634f, 5, 0) == 0.634f);
}

}

int main() {
	const test::test_case tests[] = {
		{"percent_rounds_to_whole_numbers", percent_rounds_to_whole_numbers},
		{"steps_from_a_multiple_move_a_whole_step", steps_from_a_multiple_move_a_whole_step},
		{"steps_between_multiples_land_on_the_next_one", steps_between_multiples_land_on_the_next_one},
		{"steps_of_one_percent", steps_of_one_percent},
		{"steps_go_past_100_and_stop_at_0", steps_go_past_100_and_stop_at_0},
		{"no_steps_keep_the_volume", no_steps_keep_the_volume},
	};
	return test::run_tests(tests);
}
