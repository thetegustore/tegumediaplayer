// Crossfeed compared against libbs2b for all three levels (Default, Chu Moy, Jan Meier) across
// sample rates, and audio past full scale, which bs2b clips and the player's crossfeed passes on.
// libbs2b is linked only into this test, never into the player.

#include "audio/crossfeed.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <cstdint>
#define _INT8_T_DECLARED
#define _UINT8_T_DECLARED
#define _INT16_T_DECLARED
#define _UINT16_T_DECLARED
#define _INT32_T_DECLARED
#define _UINT32_T_DECLARED
#include <bs2b.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace tegu;

namespace {

// Impulses on each side, tones, and noise in the second half, all within half of full scale
std::vector<float> make_test_signal(size_t frames, int sample_rate) {
	std::vector<float> signal(frames * 2, 0.0f);
	signal[0] = 0.45f;
	signal[3] = -0.4f;
	std::mt19937 rng(42);
	std::uniform_real_distribution<float> dist(-0.55f, 0.55f);
	for (size_t i = 64; i < frames; i++) {
		double t = double(i) / double(sample_rate);
		float l = float(0.3 * std::sin(2.0 * std::numbers::pi * 220.0 * t) + 0.15 * std::sin(2.0 * std::numbers::pi * 3500.0 * t));
		float r = float(0.25 * std::cos(2.0 * std::numbers::pi * 440.0 * t));
		if (i > frames / 2) {
			l += 0.2f * dist(rng);
			r += 0.2f * dist(rng);
		}
		signal[i * 2] = l;
		signal[i * 2 + 1] = r;
	}
	return signal;
}

void matches_libbs2b_for_all_three_levels() {
	struct level_pair {
		const char* name;
		crossfeed_level ours;
		uint32_t bs2b_level;
	};
	constexpr level_pair levels[] = {
		{"Default", crossfeed_level::standard, BS2B_DEFAULT_CLEVEL},
		{"Chu Moy", crossfeed_level::cmoy, BS2B_CMOY_CLEVEL},
		{"Jan Meier", crossfeed_level::jmeier, BS2B_JMEIER_CLEVEL},
	};
	constexpr int rates[] = {44100, 48000, 96000};
	constexpr size_t frames = 8192;

	for (int rate : rates) {
		std::vector<float> input = make_test_signal(frames, rate);
		for (const level_pair& lp : levels) {
			std::vector<float> ours = input;
			std::vector<float> ref = input;

			// Process in varying block sizes to exercise state continuity
			crossfeed cf(lp.ours, rate);
			size_t pos = 0;
			constexpr size_t chunks[] = {1, 7, 128, 513, 1024};
			size_t ci = 0;
			while (pos < frames) {
				size_t n = std::min(chunks[ci++ % std::size(chunks)], frames - pos);
				cf.process(ours.data() + pos * 2, n);
				pos += n;
			}

			t_bs2bdp b = bs2b_open();
			CHECK(b != nullptr);
			bs2b_set_srate(b, uint32_t(rate));
			bs2b_set_level(b, lp.bs2b_level);
			bs2b_cross_feed_f(b, ref.data(), int(frames));
			bs2b_close(b);

			// libbs2b clips at full scale, which the signal stays clear of, so the two compare as filters
			float worst = 0.0f, peak = 0.0f;
			for (size_t i = 0; i < ours.size(); i++) {
				worst = std::max(worst, std::fabs(ours[i] - ref[i]));
				peak = std::max(peak, std::fabs(ref[i]));
			}
			CHECK(peak < 1.0f);
			CHECK(worst < 1e-6f);
			if (worst >= 1e-6f)
				std::fprintf(stderr, "  %s at %d Hz differed by %g\n", lp.name, rate, double(worst));
		}
	}
}

// Audio past full scale isn't clipped, since the volume and the limiter come after: twice the input
// gives twice the output
void audio_past_full_scale_passes_on() {
	std::vector<float> input = make_test_signal(4096, 48000);
	std::vector<float> loud = input;
	for (float& s : loud)
		s *= 4;
	crossfeed quiet_filter(crossfeed_level::jmeier, 48000), loud_filter(crossfeed_level::jmeier, 48000);
	quiet_filter.process(input.data(), 4096);
	loud_filter.process(loud.data(), 4096);
	float worst = 0, peak = 0;
	for (size_t i = 0; i < input.size(); i++) {
		worst = std::max(worst, std::fabs(loud[i] - 4 * input[i]));
		peak = std::max(peak, std::fabs(loud[i]));
	}
	CHECK(peak > 1.5f);
	CHECK(worst < 1e-5f);
}

void off_leaves_samples_unchanged() {
	std::vector<float> input = make_test_signal(512, 48000);
	std::vector<float> out = input;
	crossfeed cf(crossfeed_level::off, 48000);
	CHECK(!cf.active());
	cf.process(out.data(), 512);
	CHECK(out == input);
}

void reset_clears_filter_history() {
	std::vector<float> input = make_test_signal(1024, 48000);
	std::vector<float> first = input;
	std::vector<float> second = input;
	crossfeed cf(crossfeed_level::cmoy, 48000);
	cf.process(first.data(), 1024);
	cf.reset();
	cf.process(second.data(), 1024);
	CHECK(first == second);
}

}

int main() {
	const test::test_case tests[] = {
		{"matches_libbs2b_for_all_three_levels", matches_libbs2b_for_all_three_levels},
		{"audio_past_full_scale_passes_on", audio_past_full_scale_passes_on},
		{"off_leaves_samples_unchanged", off_leaves_samples_unchanged},
		{"reset_clears_filter_history", reset_clears_filter_history},
	};
	return test::run_tests(tests);
}
