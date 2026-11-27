// Playback clocks: how fast they advance at a speed, changes of speed and pause that keep the
// position where it was, and the start a new stream shows before it plays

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

// Set a device delay before the stream's first sample plays, the clock shows the start, paused too,
// while get() still gives the position for keeping the video in time
void a_new_stream_shows_its_start_until_it_plays() {
	std::atomic<int> serial = 0;
	tegu::clock c(serial);
	c.set_at(1.48, 0, clock_time(), 1.5);
	c.set_paused(true);
	CHECK(c.shown() == 1.5);
	CHECK(std::fabs(c.get() - 1.48) < 0.01);
	c.set_paused(false);
	Sleep(60);
	double shown = c.shown();
	CHECK(shown > 1.5 && std::fabs(shown - c.get()) < 0.001);
}

// Once the position passed the start, a jump back within the stream, as a loop makes, shows as it is
void a_loop_back_after_the_start_shows_as_it_is() {
	std::atomic<int> serial = 0;
	tegu::clock c(serial);
	c.set_at(1.48, 0, clock_time(), 1.5);
	c.set_at(1.6, 0, clock_time(), 1.62);
	c.set_at(0.5, 0, clock_time(), 0.52);
	CHECK(std::fabs(c.shown() - 0.5) < 0.01);
}

// A seek is a new serial, whose start the clock shows again
void a_seek_shows_the_new_start() {
	std::atomic<int> serial = 0;
	tegu::clock c(serial);
	c.set_at(1.6, 0, clock_time(), 1.62);
	serial = 1;
	c.set_at(9.98, 1, clock_time(), 10);
	c.set_paused(true);
	CHECK(c.shown() == 10);
}

// A clock that follows another, as the external clock follows the video, shows its start too
void a_synced_clock_takes_the_start() {
	std::atomic<int> serial = 0;
	tegu::clock video(serial), external(serial);
	video.set_at(1.48, 0, clock_time(), 1.5);
	video.set_paused(true);
	external.set_paused(true);
	external.sync_to(video, 10);
	CHECK(external.shown() == 1.5);
}

}

int main() {
	const test::test_case tests[] = {
		{"advances_by_its_speed", advances_by_its_speed},
		{"a_change_of_speed_keeps_the_position", a_change_of_speed_keeps_the_position},
		{"a_paused_clock_stays_put_at_any_speed", a_paused_clock_stays_put_at_any_speed},
		{"a_new_stream_shows_its_start_until_it_plays", a_new_stream_shows_its_start_until_it_plays},
		{"a_loop_back_after_the_start_shows_as_it_is", a_loop_back_after_the_start_shows_as_it_is},
		{"a_seek_shows_the_new_start", a_seek_shows_the_new_start},
		{"a_synced_clock_takes_the_start", a_synced_clock_takes_the_start},
	};
	return test::run_tests(tests);
}
