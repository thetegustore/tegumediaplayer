// Playback clocks: how fast they advance at a speed, and changes of speed and pause that keep the
// position where it was

#include "player/clock.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <windows.h>

#include <cmath>

using namespace tegu;

namespace {

// How far the clock advances for each second of clock_time() over a short wait
double rate(const tegu::clock& c) {
	double start_time = clock_time();
	double start = c.get();
	Sleep(200);
	return (c.get() - start) / (clock_time() - start_time);
}

void advances_by_its_speed() {
	std::atomic<int> serial = 0;
	tegu::clock c(serial);
	c.set(10, 0);
	CHECK(std::fabs(rate(c) - 1) < 0.05);
	c.set_speed(2.5);
	CHECK(std::fabs(rate(c) - 2.5) < 0.1);
	c.set_speed(0.25);
	CHECK(std::fabs(rate(c) - 0.25) < 0.02);
}

void a_change_of_speed_keeps_the_position() {
	std::atomic<int> serial = 0;
	tegu::clock c(serial);
	c.set(10, 0);
	double before = c.get();
	c.set_speed(100);
	CHECK(std::fabs(c.get() - before) < 0.05);
}

void a_paused_clock_stays_put_at_any_speed() {
	std::atomic<int> serial = 0;
	tegu::clock c(serial);
	c.set(10, 0);
	c.set_paused(true);
	double paused_at = c.get();
	c.set_speed(4);
	Sleep(50);
	CHECK(c.get() == paused_at);
	c.set_paused(false);
	CHECK(std::fabs(rate(c) - 4) < 0.15);
}

}

int main() {
	const test::test_case tests[] = {
		{"advances_by_its_speed", advances_by_its_speed},
		{"a_change_of_speed_keeps_the_position", a_change_of_speed_keeps_the_position},
		{"a_paused_clock_stays_put_at_any_speed", a_paused_clock_stays_put_at_any_speed},
	};
	return test::run_tests(tests);
}
