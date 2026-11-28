// Speed steps that land on multiples of the step and stop at the slowest speed

#include "app/speed_steps.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

void steps_from_a_multiple_move_a_whole_step() {
	CHECK(step_speed(1, 5, 1) == 1.05);
	CHECK(step_speed(1, 5, -1) == 0.95);
	CHECK(step_speed(1.5, 5, 3) == 1.65);
}

void steps_between_multiples_land_on_the_next_one() {
	CHECK(step_speed(1.0594630943592953, 5, 1) == 1.1);
	CHECK(step_speed(1.0594630943592953, 5, -1) == 1.05);
	CHECK(step_speed(1.07, 5, -1) == 1.05);
}

void steps_stop_at_the_slowest_speed() {
	CHECK(step_speed(0.05, 5, -1) == slowest_stepped_speed);
	CHECK(step_speed(slowest_stepped_speed, 5, -1) == slowest_stepped_speed);
	CHECK(step_speed(slowest_stepped_speed, 5, 1) == 0.05);
}

void no_steps_keep_the_speed() {
	CHECK(step_speed(1.0594630943592953, 5, 0) == 1.0594630943592953);
}

}

int main() {
	const test::test_case tests[] = {
		{"steps_from_a_multiple_move_a_whole_step", steps_from_a_multiple_move_a_whole_step},
		{"steps_between_multiples_land_on_the_next_one", steps_between_multiples_land_on_the_next_one},
		{"steps_stop_at_the_slowest_speed", steps_stop_at_the_slowest_speed},
		{"no_steps_keep_the_speed", no_steps_keep_the_speed},
	};
	return test::run_tests(tests);
}
