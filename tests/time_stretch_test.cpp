// Changing the speed without changing the pitch: the frequency of a tone at each speed, the length of
// the output, speed 1, changes of speed, and starting over

#include "audio/time_stretch.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/tone_frequency.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace tegu;

namespace {

constexpr int rate = 48000;

// The lowest speed the control bar's slider offers, its end, and speeds typed past it
constexpr double speeds[] = {0.01, 0.25, 0.5, 0.8, 1, 1.25, 2, 3, 8};

// A stereo tone of the amplitude, the same on both channels
std::vector<float> tone(double hz, size_t frames, double amplitude = 0.5) {
	std::vector<float> samples(frames * 2);
	for (size_t i = 0; i < frames; i++)
		samples[i * 2] = samples[i * 2 + 1] = float(amplitude * std::sin(2 * std::numbers::pi * hz * double(i) / rate));
	return samples;
}

// The input through a stretch in chunks of 1000 frames at the speed of each, then flushed
std::vector<float> stretched(const std::vector<float>& input, const std::vector<double>& chunk_speeds) {
	time_stretch stretch(2, rate);
	std::vector<float> out;
	size_t frames = input.size() / 2;
	for (size_t at = 0, chunk = 0; at < frames; at += 1000, chunk++) {
		size_t n = std::min<size_t>(1000, frames - at);
		stretch.process(input.data() + at * 2, n, chunk_speeds[chunk % chunk_speeds.size()], out);
	}
	stretch.flush(out);
	return out;
}

// The samples between the times, in seconds
std::vector<float> between(const std::vector<float>& samples, double from, double to) {
	auto first = std::min(samples.size(), size_t(from * rate) * 2);
	auto last = std::min(samples.size(), size_t(to * rate) * 2);
	return std::vector<float>(samples.begin() + std::ptrdiff_t(first), samples.begin() + std::ptrdiff_t(last));
}

// Each tone keeps its frequency within 0.1 percent, measured over a second of output
void a_tone_keeps_its_frequency_at_every_speed() {
	for (double speed : speeds) {
		for (double hz : {100.0, 440.0, 3000.0}) {
			size_t frames = size_t(std::max(0.5, 1.4 * speed) * rate);
			std::vector<float> out = stretched(tone(hz, frames), {speed});
			double measured = test::tone_frequency(between(out, 0.2, 1.2), 2, 0, rate);
			CHECK(std::fabs(measured / hz - 1) < 1e-3);
			if (std::fabs(measured / hz - 1) >= 1e-3)
				std::fprintf(stderr, "  %g Hz at speed %g came out at %g Hz\n", hz, speed, measured);
		}
	}
}

// The output has the input's frames divided by the speed, within a frame
void the_output_is_the_input_divided_by_the_speed() {
	std::mt19937 random(7);
	std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
	std::vector<float> input(size_t(rate) * 2);
	for (float& s : input)
		s = noise(random);
	for (double speed : speeds) {
		std::vector<float> out = stretched(input, {speed});
		double expected = double(rate) / speed;
		CHECK(std::fabs(double(out.size() / 2) - expected) <= 1);
		if (std::fabs(double(out.size() / 2) - expected) > 1)
			std::fprintf(stderr, "  speed %g gave %zu frames for %g\n", speed, out.size() / 2, expected);
	}
}

void speed_1_gives_the_input() {
	std::mt19937 random(3);
	std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
	std::vector<float> input(size_t(rate) * 2 + 34);
	for (float& s : input)
		s = noise(random);
	CHECK(stretched(input, {1}) == input);
}

// While the speed changes every 1000 frames, no step between samples is larger than the tone's own
// largest, and every 10 ms keeps at least half of the tone's level
void a_change_of_speed_leaves_no_gap_or_click() {
	constexpr double hz = 440, amplitude = 0.5;
	std::vector<float> out = stretched(tone(hz, size_t(rate) * 2, amplitude), {0.75, 1.5, 1, 2, 0.5, 1.25});
	double tone_step = amplitude * 2 * std::numbers::pi * hz / rate;
	float largest = 0;
	for (size_t i = 2; i < out.size(); i += 2)
		largest = std::max(largest, std::fabs(out[i] - out[i - 2]));
	CHECK(largest < 1.1 * tone_step);

	constexpr size_t block = rate / 100;
	double quietest = 1;
	for (size_t at = 0; at + block <= out.size() / 2; at += block) {
		double sum = 0;
		for (size_t i = 0; i < block; i++)
			sum += double(out[(at + i) * 2]) * out[(at + i) * 2];
		quietest = std::min(quietest, std::sqrt(sum / block));
	}
	CHECK(quietest > 0.5 * amplitude / std::sqrt(2.0));
}

// Half a second of input at speed 0.01 gives one hop, and the rest plays at the speed that follows:
// at speed 1, the flush gives as many frames as the input held
void held_input_plays_at_the_next_speed() {
	std::vector<float> input = tone(440, size_t(rate) / 2);
	time_stretch stretch(2, rate);
	std::vector<float> out;
	stretch.process(input.data(), input.size() / 2, 0.01, out);
	CHECK(out.size() == stretch.hop() * 2);
	double held = stretch.latency();
	out.clear();
	stretch.process(nullptr, 0, 1, out);
	stretch.flush(out);
	CHECK(std::fabs(double(out.size() / 2) - held) <= 1);
}

// After a reset the stretch gives what a new one gives
void a_reset_starts_over() {
	std::vector<float> first = tone(300, 30000), second = tone(700, 30000);
	time_stretch used(2, rate), fresh(2, rate);
	std::vector<float> dropped, after_reset, from_fresh;
	used.process(first.data(), 30000, 1.5, dropped);
	used.reset();
	used.process(second.data(), 30000, 1.5, after_reset);
	fresh.process(second.data(), 30000, 1.5, from_fresh);
	CHECK(!after_reset.empty() && after_reset == from_fresh);
}

}

int main() {
	const test::test_case tests[] = {
		{"a_tone_keeps_its_frequency_at_every_speed", a_tone_keeps_its_frequency_at_every_speed},
		{"the_output_is_the_input_divided_by_the_speed", the_output_is_the_input_divided_by_the_speed},
		{"speed_1_gives_the_input", speed_1_gives_the_input},
		{"a_change_of_speed_leaves_no_gap_or_click", a_change_of_speed_leaves_no_gap_or_click},
		{"held_input_plays_at_the_next_speed", held_input_plays_at_the_next_speed},
		{"a_reset_starts_over", a_reset_starts_over},
	};
	return test::run_tests(tests);
}
