// Steps that land on multiples of the step

#include "util/number_steps.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

void steps_from_a_multiple_move_a_whole_step() {
	CHECK(step_to_multiple(65, 5, 1) == 70);
	CHECK(step_to_multiple(65, 5, -2) == 55);
}

void steps_between_multiples_land_on_the_next_one() {
	CHECK(step_to_multiple(63, 5, 1) == 65);
	CHECK(step_to_multiple(63, 5, -1) == 60);
	CHECK(step_to_multiple(67, 5, -2) == 60);
}

void steps_can_go_below_0() {
	CHECK(step_to_multiple(3, 5, -1) == 0);
	CHECK(step_to_multiple(5, 5, -2) == -5);
}

void no_steps_keep_the_value() {
	CHECK(step_to_multiple(63, 5, 0) == 63);
}

}

int main() {
	const test::test_case tests[] = {
		{"steps_from_a_multiple_move_a_whole_step", steps_from_a_multiple_move_a_whole_step},
		{"steps_between_multiples_land_on_the_next_one", steps_between_multiples_land_on_the_next_one},
		{"steps_can_go_below_0", steps_can_go_below_0},
		{"no_steps_keep_the_value", no_steps_keep_the_value},
	};
	return test::run_tests(tests);
}
