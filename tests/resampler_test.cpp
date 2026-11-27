// The resampler: the sinc filter against swresample's default, the other kinds against their
// definitions, a ratio that changes on every frame, input in pieces, the end of a stream and
// starting over

#include "audio/resampler.hpp"

#include "support/check.hpp"
#include "support/resampling_quality.hpp"
#include "support/run.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

using namespace tegu;

namespace {

struct rate_pair {
	int in;
	int out;
	double speed;
};

// Common rates, and speeds from the slowest the speed slider gives to the fastest
constexpr rate_pair pairs[] = {
	{44100, 48000, 1},
	{48000, 44100, 1},
	{96000, 48000, 1},
	{48000, 96000, 1},
	{22050, 48000, 1},
	{192000, 48000, 1},
	{44100, 44100, 1.25},
	{44100, 48000, 0.01},
	{48000, 48000, 0.5},
	{44100, 48000, 2},
	{44100, 48000, 3},
};

// Below this, the measures show the rounding of 32-bit float samples rather than the filter
constexpr double float_floor = -120;

void sinc_is_no_worse_than_swresample() {
	for (const rate_pair& p : pairs) {
		double in_rate = p.in * p.speed;
		test::resampling_quality theirs = test::measure_resampling(test::swresample(int(std::lround(in_rate)), p.out), in_rate, p.out);
		test::resampling_quality ours = test::measure_resampling(test::player_resampler(resampler_kind::sinc, resampler::default_zero_crossings, in_rate / p.out), in_rate, p.out);
		bool ripple = ours.ripple <= theirs.ripple + 1e-4; // the measure's own rounding
		bool stopband = ours.stopband <= theirs.stopband;
		bool noise = std::max(ours.noise, float_floor) <= std::max(theirs.noise, float_floor);
		CHECK(ripple && stopband && noise);
		if (!ripple || !stopband || !noise)
			std::fprintf(stderr, "  %d to %d at %g: ripple %g against %g, stopband %g against %g, noise %g against %g\n", p.in, p.out, p.speed, ours.ripple, theirs.ripple, ours.stopband, theirs.stopband, ours.noise, theirs.noise);
	}
}

// Noise, with silence before it as the resampler starts with
std::vector<float> noise(size_t frames) {
	std::mt19937 random(7);
	std::uniform_real_distribution<float> sample(-1, 1);
	std::vector<float> samples(frames);
	for (float& s : samples)
		s = sample(random);
	return samples;
}

float at(const std::vector<float>& x, ptrdiff_t i) {
	return i >= 0 && size_t(i) < x.size() ? x[size_t(i)] : 0.0f;
}

// The cubic Hermite spline through the samples, with the tangents of a Catmull-Rom spline, which is
// the polynomial Niemitalo's 4-point third-order Hermite interpolator evaluates
double hermite(const std::vector<float>& x, ptrdiff_t n, double t) {
	double y0 = at(x, n), y1 = at(x, n + 1);
	double m0 = (at(x, n + 1) - at(x, n - 1)) / 2, m1 = (at(x, n + 2) - at(x, n)) / 2;
	double t2 = t * t, t3 = t2 * t;
	return (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * m0 + (-2 * t3 + 3 * t2) * y1 + (t3 - t2) * m1;
}

void interpolators_give_their_definitions() {
	std::vector<float> input = noise(1000);
	constexpr double ratio = 0.7317;
	for (resampler_kind kind : {resampler_kind::cubic, resampler_kind::linear, resampler_kind::nearest}) {
		std::vector<float> out = test::player_resampler(kind, 0, ratio)(input);
		CHECK(out.size() == size_t(std::ceil(input.size() / ratio)));
		double worst = 0;
		for (size_t k = 0; k < out.size(); k++) {
			double position = double(k) * ratio;
			auto n = ptrdiff_t(std::floor(position));
			double t = position - double(n);
			double expected = kind == resampler_kind::cubic ? hermite(input, n, t) : kind == resampler_kind::linear ? at(input, n) + t * (at(input, n + 1) - at(input, n)) : at(input, t < 0.5 ? n : n + 1);
			worst = std::max(worst, std::fabs(out[k] - expected));
		}
		CHECK(worst < 1e-5);
	}
}

// A tone whose ratio changes on every output frame stays the tone, at the input positions the
// output frames reach
void a_ratio_that_changes_on_every_frame_has_no_step() {
	constexpr double cycles = 0.05; // of the input, in each input frame
	constexpr size_t frames = 40000;
	std::vector<float> input = test::sine(frames, cycles, 0.5);
	resampler r(resampler_kind::sinc, 1, resampler::default_zero_crossings);
	std::vector<float> out;
	std::vector<double> positions;
	double position = 0;
	for (size_t at_frame = 0; at_frame < frames;) {
		// The ratio sweeps from 0.8 to 1.6 and back, set before each output frame
		double ratio = 1.2 + 0.4 * std::sin(double(positions.size()) / 2000);
		r.set_ratio(ratio);
		size_t before = out.size();
		while (out.size() == before && at_frame < frames)
			r.process(input.data() + at_frame++, 1, out);
		for (size_t i = before; i < out.size(); i++) {
			positions.push_back(position);
			position += ratio;
		}
	}

	// Away from the start, where silence comes before the tone
	double worst = 0;
	for (size_t k = positions.size() / 10; k < positions.size(); k++)
		worst = std::max(worst, std::fabs(out[k] - 0.5 * std::sin(2 * std::numbers::pi * cycles * positions[k])));
	CHECK(worst < 1e-3);
	if (worst >= 1e-3)
		std::fprintf(stderr, "  off by %g\n", worst);
}

void the_end_of_a_stream_plays_every_frame_it_accounts_for() {
	for (const rate_pair& p : pairs) {
		double ratio = p.in * p.speed / p.out;
		for (resampler_kind kind : {resampler_kind::sinc, resampler_kind::cubic}) {
			constexpr size_t frames = 4801;
			std::vector<float> out = test::player_resampler(kind, resampler::default_zero_crossings, ratio)(std::vector<float>(frames, 0.25f));
			auto expected = size_t(std::ceil(frames / ratio));
			CHECK(out.size() == expected);
			if (out.size() != expected)
				std::fprintf(stderr, "  %d to %d at %g: %zu frames, not %zu\n", p.in, p.out, p.speed, out.size(), expected);
		}
	}
}

// The input in pieces of the size, then the end
std::vector<float> resample_in_pieces(resampler& r, const std::vector<float>& input, size_t piece) {
	std::vector<float> out;
	for (size_t done = 0; done < input.size(); done += piece)
		r.process(input.data() + done, std::min(piece, input.size() - done), out);
	r.flush(out);
	return out;
}

// Whether the ratio comes as a double or as the rates, the output frames sit at the same positions
// whatever the size of the pieces the input comes in
void the_output_is_the_same_however_the_input_comes_in() {
	std::vector<float> input = noise(30000);
	for (const rate_pair& p : pairs) {
		for (bool rates : {false, true}) {
			if (rates && p.speed != 1)
				continue;
			std::vector<float> whole;
			for (size_t piece : {input.size(), size_t(4096), size_t(1000), size_t(1)}) {
				resampler r(resampler_kind::sinc, 1, resampler::default_zero_crossings);
				if (rates)
					r.set_rates(p.in, p.out);
				else
					r.set_ratio(p.in * p.speed / p.out);
				std::vector<float> out = resample_in_pieces(r, input, piece);
				if (whole.empty())
					whole = out;
				CHECK(out == whole);
				if (out != whole)
					std::fprintf(stderr, "  %d to %d at %g, %s, in pieces of %zu: %zu frames against %zu\n", p.in, p.out, p.speed, rates ? "rates" : "ratio", piece, out.size(), whole.size());
			}
		}
	}
}

// With the rates, an input whose length the rates convert to a whole number of frames, such as
// 22050 frames from 44.1 kHz to 48 kHz, gives that number, where the ratio's double falls short
void fixed_rates_give_the_length_the_rates_give() {
	for (const rate_pair& p : pairs) {
		if (p.speed != 1)
			continue;
		for (size_t frames : {size_t(1), size_t(4801), size_t(p.in / 2), size_t(p.in) * 3, size_t(p.in) * 3 + 7}) {
			resampler r(resampler_kind::sinc, 1, resampler::default_zero_crossings);
			r.set_rates(p.in, p.out);
			std::vector<float> out = resample_in_pieces(r, std::vector<float>(frames, 0.25f), 4096);
			size_t expected = (frames * size_t(p.out) + size_t(p.in) - 1) / size_t(p.in);
			CHECK(out.size() == expected);
			if (out.size() != expected)
				std::fprintf(stderr, "  %d to %d, %zu frames: %zu, not %zu\n", p.in, p.out, frames, out.size(), expected);
		}
	}
}

void a_reset_leaves_nothing_of_the_old_stream() {
	constexpr int channels = 6;
	resampler r(resampler_kind::sinc, channels, resampler::default_zero_crossings);
	r.set_ratio(44100.0 / 48000);
	std::vector<float> loud(4096 * channels, 0.9f), out;
	r.process(loud.data(), 4096, out);
	r.reset();
	out.clear();
	std::vector<float> silence(4096 * channels, 0.0f);
	r.process(silence.data(), 4096, out);
	r.flush(out);
	CHECK(!out.empty());
	CHECK(std::ranges::all_of(out, [](float s) { return s == 0; }));
}

void the_same_rate_passes_through_untouched() {
	std::vector<float> input = noise(5000);
	std::vector<float> out = test::player_resampler(resampler_kind::sinc, resampler::default_zero_crossings, 1)(input);
	CHECK(out == input);
}

}

int main() {
	const test::test_case tests[] = {
		{"sinc_is_no_worse_than_swresample", sinc_is_no_worse_than_swresample},
		{"interpolators_give_their_definitions", interpolators_give_their_definitions},
		{"a_ratio_that_changes_on_every_frame_has_no_step", a_ratio_that_changes_on_every_frame_has_no_step},
		{"the_end_of_a_stream_plays_every_frame_it_accounts_for", the_end_of_a_stream_plays_every_frame_it_accounts_for},
		{"the_output_is_the_same_however_the_input_comes_in", the_output_is_the_same_however_the_input_comes_in},
		{"fixed_rates_give_the_length_the_rates_give", fixed_rates_give_the_length_the_rates_give},
		{"a_reset_leaves_nothing_of_the_old_stream", a_reset_leaves_nothing_of_the_old_stream},
		{"the_same_rate_passes_through_untouched", the_same_rate_passes_through_untouched},
	};
	return test::run_tests(tests);
}
