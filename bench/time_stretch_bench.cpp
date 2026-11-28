// The CPU time of keeping the pitch at each speed: milliseconds to make 30 seconds of output from
// noise at 48 kHz, fed as the player feeds it, and that time as a share of the 30 seconds

#include "audio/time_stretch.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace tegu;

namespace {

constexpr int rate = 48000;
constexpr double output_seconds = 30;

// The best of a few runs, in milliseconds
double time_stretching(int channels, double speed) {
	auto input_frames = size_t(output_seconds * speed * rate);
	std::mt19937 random(1);
	std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
	std::vector<float> input(input_frames * size_t(channels));
	for (float& s : input)
		s = noise(random);

	// The player hands over 20 ms of output's worth of input at a time
	auto slice = size_t(std::ceil(0.02 * rate * speed));
	double best = 1e9;
	for (int run = 0; run < 3; run++) {
		time_stretch stretch(channels, rate);
		std::vector<float> out;
		auto start = std::chrono::steady_clock::now();
		for (size_t at = 0; at < input_frames; at += slice) {
			out.clear();
			stretch.process(input.data() + at * size_t(channels), std::min(slice, input_frames - at), speed, out);
		}
		best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	return best;
}

}

int main() {
	for (int channels : {2, 6}) {
		std::printf("%d channels, %g s of output at %d Hz\n", channels, output_seconds, rate);
		for (double speed : {0.5, 1.0, 1.25, 2.0, 3.0, 8.0}) {
			double ms = time_stretching(channels, speed);
			std::printf("  speed %-5g %8.1f ms  %5.2f%% of one core\n", speed, ms, ms / (output_seconds * 10));
		}
	}
}
