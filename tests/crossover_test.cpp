// Fourth-order Linkwitz-Riley crossover and subwoofer bass management

#include "audio/channel_mix.hpp"
#include "audio/crossover.hpp"

#include <tegu/layouts.h>

#include "support/check.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

using namespace tegu;
using namespace tegu::layouts;

namespace {

// Measures steady-state gain of a sine at hz through a filter, skipping the initial transient
struct sine_response {
	double low_gain = 0;
	double high_gain = 0;
	double sum_gain = 0;
};

sine_response measure_lr4(double cutoff_hz, double sample_rate, double freq_hz) {
	lr4_crossover xover(cutoff_hz, sample_rate);
	int settle = int(sample_rate * 0.5);
	int measure = int(sample_rate * 0.5);
	double w = 2.0 * std::numbers::pi * freq_hz / sample_rate;

	double low_sq = 0, high_sq = 0, sum_sq = 0, in_sq = 0;
	for (int n = 0; n < settle + measure; n++) {
		double x = std::sin(w * n);
		double low = 0, high = 0;
		xover.split(x, low, high);
		if (n >= settle) {
			in_sq += x * x;
			low_sq += low * low;
			high_sq += high * high;
			double s = low + high;
			sum_sq += s * s;
		}
	}
	return {std::sqrt(low_sq / in_sq), std::sqrt(high_sq / in_sq), std::sqrt(sum_sq / in_sq)};
}

void lr4_is_minus_6_db_at_cutoff_and_sums_flat() {
	for (double sample_rate : {44100.0, 48000.0}) {
		for (double cutoff : {80.0, 120.0}) {
			// Both low and high outputs are -6 dB (amplitude 0.5) at the crossover frequency
			sine_response at_cutoff = measure_lr4(cutoff, sample_rate, cutoff);
			CHECK(std::fabs(at_cutoff.low_gain - 0.5) < 1e-3);
			CHECK(std::fabs(at_cutoff.high_gain - 0.5) < 1e-3);
			CHECK(std::fabs(at_cutoff.sum_gain - 1.0) < 1e-3);

			// One octave away, a fourth-order Linkwitz-Riley rolls off by ~24 dB (amplitude ~1/17)
			sine_response octave_below = measure_lr4(cutoff, sample_rate, cutoff / 2.0);
			CHECK(octave_below.low_gain > 0.9);
			CHECK(octave_below.high_gain < 0.08);
			sine_response octave_above = measure_lr4(cutoff, sample_rate, cutoff * 2.0);
			CHECK(octave_above.high_gain > 0.9);
			CHECK(octave_above.low_gain < 0.08);

			// Across the audio band, low + high adds up to a flat 0 dB response
			for (double freq : {20.0, 40.0, 60.0, 80.0, 100.0, 160.0, 320.0, 1000.0, 5000.0, 12000.0}) {
				sine_response r = measure_lr4(cutoff, sample_rate, freq);
				CHECK(std::fabs(r.sum_gain - 1.0) < 1e-3);
				if (std::fabs(r.sum_gain - 1.0) >= 1e-3)
					std::fprintf(stderr, "  LR4 fc=%g fs=%g at %g Hz: sum=%g\n", cutoff, sample_rate, freq, r.sum_gain);
			}
		}
	}
}

void bass_management_moves_lows_to_lfe_and_keeps_highs_on_mains() {
	constexpr int rate = 48000;
	constexpr double cutoff = 80.0;
	subwoofer_crossover xover(surround_5_1, rate, cutoff);
	CHECK(xover.active());

	// 40 Hz tone on FL should move almost entirely to LFE
	auto run_tone = [&](double freq_hz, double fl_amp, double lfe_amp, double& fl_rms, double& lfe_rms) {
		xover.reset();
		int total = rate;
		int settle = rate / 2;
		std::vector<float> buf(size_t(total) * 6, 0.0f);
		double w = 2.0 * std::numbers::pi * freq_hz / rate;
		for (int n = 0; n < total; n++) {
			buf[size_t(n) * 6 + 0] = float(fl_amp * std::sin(w * n));
			buf[size_t(n) * 6 + 3] = float(lfe_amp * std::sin(w * n));
		}
		xover.process(buf.data(), size_t(total));
		double fl_sq = 0, lfe_sq = 0;
		for (int n = settle; n < total; n++) {
			fl_sq += double(buf[size_t(n) * 6 + 0]) * buf[size_t(n) * 6 + 0];
			lfe_sq += double(buf[size_t(n) * 6 + 3]) * buf[size_t(n) * 6 + 3];
		}
		fl_rms = std::sqrt(fl_sq / (total - settle));
		lfe_rms = std::sqrt(lfe_sq / (total - settle));
	};

	double fl_rms = 0, lfe_rms = 0;
	double unit_rms = std::sqrt(0.5);

	// 40 Hz (one octave below 80 Hz): moves to LFE
	run_tone(40.0, 1.0, 0.0, fl_rms, lfe_rms);
	CHECK(lfe_rms / unit_rms > 0.9);
	CHECK(fl_rms / unit_rms < 0.08);

	// 500 Hz (well above 80 Hz): stays on FL
	run_tone(500.0, 1.0, 0.0, fl_rms, lfe_rms);
	CHECK(fl_rms / unit_rms > 0.99);
	CHECK(lfe_rms / unit_rms < 0.01);

	// At 80 Hz, FL redirected bass (0.5) and existing LFE (1.0) stay in phase and sum to 1.5
	run_tone(80.0, 1.0, 1.0, fl_rms, lfe_rms);
	CHECK(std::fabs(fl_rms / unit_rms - 0.5) < 0.01);
	CHECK(std::fabs(lfe_rms / unit_rms - 1.5) < 0.01);
}

// A main speaker's high band and the bass it sends to the LFE add up to the input's level at every
// frequency, so a subwoofer next to the speaker hears no dip at the crossover
void bass_management_sums_flat_across_frequency() {
	constexpr int rate = 48000;
	for (double cutoff : {40.0, 80.0, 200.0}) {
		for (double freq : {20.0, 40.0, 60.0, 80.0, 120.0, 200.0, 400.0, 1000.0, 5000.0, 12000.0}) {
			subwoofer_crossover xover(surround_5_1, rate, cutoff);
			int total = rate;
			int settle = rate / 2;
			std::vector<float> buf(size_t(total) * 6, 0.0f);
			double w = 2.0 * std::numbers::pi * freq / rate;
			for (int n = 0; n < total; n++)
				buf[size_t(n) * 6 + 0] = float(std::sin(w * n));
			xover.process(buf.data(), size_t(total));
			double sum_sq = 0, in_sq = 0;
			for (int n = settle; n < total; n++) {
				double s = double(buf[size_t(n) * 6 + 0]) + double(buf[size_t(n) * 6 + 3]);
				sum_sq += s * s;
				in_sq += std::sin(w * n) * std::sin(w * n);
			}
			double gain = std::sqrt(sum_sq / in_sq);
			CHECK(std::fabs(gain - 1.0) < 1e-3);
			if (std::fabs(gain - 1.0) >= 1e-3)
				std::fprintf(stderr, "  fc=%g at %g Hz: sum=%g\n", cutoff, freq, gain);
		}
	}
}

// With prevent clipping, full-scale bass on every speaker still fits the LFE after the crossover adds
// the mains' bass to it
void prevent_clipping_leaves_room_for_the_redirected_bass() {
	constexpr int rate = 48000;
	subwoofer_crossover xover(surround_5_1, rate, 80.0);
	mix_options options;
	options.prevent_clipping = true;
	options.bass_to_lfe = xover.active();
	channel_mix mix(surround_5_1, surround_5_1, options, rate);

	int total = rate;
	std::vector<float> in(size_t(total) * 6), out(size_t(total) * 6);
	double w = 2.0 * std::numbers::pi * 30.0 / rate;
	for (int n = 0; n < total; n++) {
		for (size_t c = 0; c < 6; c++)
			in[size_t(n) * 6 + c] = float(std::sin(w * n));
	}
	mix.apply(in.data(), size_t(total), out.data());
	xover.process(out.data(), size_t(total));
	float peak = 0;
	for (int n = rate / 2; n < total; n++)
		peak = std::max(peak, std::fabs(out[size_t(n) * 6 + 3]));
	CHECK(peak <= 1.0f);
	CHECK(peak > 0.9f);
}

void crossover_without_lfe_or_when_off_does_nothing() {
	subwoofer_crossover no_lfe(stereo, 48000, 80.0);
	CHECK(!no_lfe.active());
	float samples[4] = {0.25f, -0.5f, 0.75f, -1.0f};
	float before[4] = {0.25f, -0.5f, 0.75f, -1.0f};
	no_lfe.process(samples, 2);
	CHECK(std::equal(samples, samples + 4, before));

	subwoofer_crossover off(surround_5_1, 48000, 0.0);
	CHECK(!off.active());
}

}

int main() {
	const test::test_case tests[] = {
		{"lr4_is_minus_6_db_at_cutoff_and_sums_flat", lr4_is_minus_6_db_at_cutoff_and_sums_flat},
		{"bass_management_moves_lows_to_lfe_and_keeps_highs_on_mains", bass_management_moves_lows_to_lfe_and_keeps_highs_on_mains},
		{"bass_management_sums_flat_across_frequency", bass_management_sums_flat_across_frequency},
		{"prevent_clipping_leaves_room_for_the_redirected_bass", prevent_clipping_leaves_room_for_the_redirected_bass},
		{"crossover_without_lfe_or_when_off_does_nothing", crossover_without_lfe_or_when_off_does_nothing},
	};
	return test::run_tests(tests);
}
