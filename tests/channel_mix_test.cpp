// The channel mix: swresample's matrix for the positions it knows, ITU-R BS.2127-1's rules for the
// others, and channels of unknown position left silent

#include "audio/channel_mix.hpp"

#include <tegu/layouts.h>

#include "ffmpeg/ffmpeg.hpp"
#include "support/check.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

using namespace tegu;
using namespace tegu::layouts;

namespace {

constexpr double r = 0.70710678118654752;

// The positions swresample mixes when the output lacks them, by swr_build_matrix2
bool swresample_mixes(tegu_speaker s) {
	switch (s) {
	case FL: case FR: case FC: case LFE: case BL: case BR: case FLC: case FRC: case BC: case SL: case SR: case TFL: case TFR:
		return true;
	default:
		return false;
	}
}

// FFmpeg's layout of the speakers, which come in the order of their numbers in each named layout
AVChannelLayout ffmpeg_layout(std::span<const tegu_speaker> speakers) {
	uint64_t mask = 0;
	for (tegu_speaker s : speakers)
		mask |= uint64_t(1) << unsigned(s);
	AVChannelLayout layout = {};
	av_channel_layout_from_mask(&layout, mask);
	return layout;
}

// Compares the player's matrix with swresample's for the input channels whose positions swresample
// mixes. Returns false when swresample refuses the layouts.
bool compare_with_swresample(std::string_view in_name, std::span<const tegu_speaker> in, std::string_view out_name, std::span<const tegu_speaker> out, const downmix_levels& levels) {
	// swresample scales a matrix of 64 by 64 whatever the layouts, as swr_init passes it one
	constexpr size_t stride = 64;
	AVChannelLayout in_layout = ffmpeg_layout(in), out_layout = ffmpeg_layout(out);
	std::vector<double> theirs(stride * stride);
	int ret = swr_build_matrix2(&in_layout, &out_layout, levels.center, levels.surround, levels.lfe, INT_MAX, 1, theirs.data(), ptrdiff_t(stride), AV_MATRIX_ENCODING_NONE, nullptr);
	av_channel_layout_uninit(&in_layout);
	av_channel_layout_uninit(&out_layout);
	if (ret < 0)
		return false;
	std::vector<double> ours = mix_matrix(in, out, {levels});
	bool has_lfe2 = std::ranges::find(in, LFE2) != in.end();
	for (size_t o = 0; o < out.size(); o++) {
		for (size_t i = 0; i < in.size(); i++) {
			// The first low frequency channel shares its speaker with a second one, which swresample drops
			if (!swresample_mixes(in[i]) || (in[i] == LFE && has_lfe2))
				continue;
			double a = ours[o * in.size() + i], b = theirs[o * stride + i];
			CHECK(std::fabs(a - b) < 1e-12);
			if (std::fabs(a - b) >= 1e-12)
				std::fprintf(stderr, "  %.*s to %.*s: channel %zu into %zu is %g, swresample's %g\n", int(in_name.size()), in_name.data(), int(out_name.size()), out_name.data(), i, o, a, b);
		}
	}
	return true;
}

void each_named_layout_mixes_as_swresample_does() {
	const named_layout targets[] = {{"stereo", stereo}, {"5.1", surround_5_1}, {"7.1", surround_7_1}};
	// swresample has no height level, and mixes the top front pair at what is the height level's default
	for (const downmix_levels& levels : {downmix_levels{}, downmix_levels{0.5, 0.3, downmix_levels{}.height, 0.4}}) {
		int compared = 0;
		for (const named_layout& in : named) {
			// For 22.2, swresample takes only the channels of 7.1(wide-back) and the back center, as a
			// stand-in it notes isn't remixing yet
			if (in.name == "22.2")
				continue;
			for (const named_layout& out : targets)
				compared += compare_with_swresample(in.name, in.speakers, out.name, out.speakers, levels) ? 1 : 0;
		}
		CHECK(compared > 100);
	}
}

// The weight of the input channel of the speaker in the output channel of the speaker
double weight(std::span<const tegu_speaker> in, tegu_speaker from, std::span<const tegu_speaker> out, tegu_speaker to, const downmix_levels& levels = {}) {
	std::vector<double> m = mix_matrix(in, out, {levels});
	auto i = size_t(std::ranges::find(in, from) - in.begin());
	auto o = size_t(std::ranges::find(out, to) - out.begin());
	return m[o * in.size() + i];
}

bool same(double a, double b) {
	return std::fabs(a - b) < 1e-12;
}

// ITU-R BS.2127-1, Table 16, with the height level on channels that move down a layer
void other_positions_follow_bs2127() {
	double down = downmix_levels{}.height;

	// Top center into the front pair and the surrounds at 1/2 each, which at 7.1 are its back pair
	CHECK(same(weight(surround_22_2, TC, surround_5_1, FL), down * 0.5));
	CHECK(same(weight(surround_22_2, TC, surround_5_1, BR), down * 0.5));
	CHECK(same(weight(surround_22_2, TC, surround_5_1, FC), 0));
	CHECK(same(weight(surround_22_2, TC, surround_7_1, BL), down * 0.5));
	CHECK(same(weight(surround_22_2, TC, surround_7_1, SL), 0));
	CHECK(same(weight(surround_22_2, TC, surround_7_1_4, TFL), 0.5));
	CHECK(same(weight(surround_22_2, TC, stereo, FR), down * 0.5));

	// Top back into the speaker below it, on the side, and a 7.1's back pair
	CHECK(same(weight(surround_7_1_4, TBL, surround_5_1, BL), down));
	CHECK(same(weight(surround_7_1_4, TBR, surround_7_1, BR), down));
	CHECK(same(weight(surround_7_1_4, TBL, surround_7_1, SL), 0));
	CHECK(same(weight(surround_7_1_4, TBL, stereo, FL), down * r));

	// Top front center into the center
	CHECK(same(weight(hexadecagonal, TFC, surround_5_1, FC), down));

	// Wide into the front and the surround, at 5.1 by 2/3 and 1/3 of their power
	CHECK(same(weight(hexadecagonal, WL, surround_5_1, FL), 0.81649658092772603));
	CHECK(same(weight(hexadecagonal, WL, surround_5_1, BL), 0.57735026918962576));
	CHECK(same(weight(hexadecagonal, WR, surround_7_1, SR), r));
	CHECK(same(weight(hexadecagonal, WR, stereo, FR), 1));

	// Top side between the front and the surround, or onto a 7.1's side pair
	CHECK(same(weight(surround_9_1_6, TSL, surround_5_1, FL), down * r));
	CHECK(same(weight(surround_9_1_6, TSL, surround_5_1, BL), down * r));
	CHECK(same(weight(surround_9_1_6, TSR, surround_7_1, SR), down));

	// Bottom front into the front
	CHECK(same(weight(surround_22_2, BFC, surround_5_1, FC), 1));
	CHECK(same(weight(surround_22_2, BFL, stereo, FL), 1));

	// Two low frequency channels share one speaker at -3 dB each
	CHECK(same(weight(surround_22_2, LFE2, surround_5_1, LFE), r));
	CHECK(same(weight(surround_22_2, LFE, surround_5_1, LFE), r));
}

void side_surround_and_surround_direct_fold_alike() {
	speaker_layout in = {FL, FR, FC, LFE, BL, BR, TEGU_SPEAKER_SIDE_SURROUND_LEFT, TEGU_SPEAKER_SURROUND_DIRECT_RIGHT};
	CHECK(same(weight(in, TEGU_SPEAKER_SIDE_SURROUND_LEFT, surround_5_1, FL), r));
	CHECK(same(weight(in, TEGU_SPEAKER_SIDE_SURROUND_LEFT, surround_5_1, BL), r));
	CHECK(same(weight(in, TEGU_SPEAKER_SURROUND_DIRECT_RIGHT, surround_5_1, FR), r));
	CHECK(same(weight(in, TEGU_SPEAKER_SURROUND_DIRECT_RIGHT, surround_7_1, SR), 1));
}

void a_channel_of_unknown_position_is_silent_everywhere() {
	speaker_layout in = {FL, FR, TEGU_SPEAKER_UNKNOWN};
	for (std::span<const tegu_speaker> out : {std::span<const tegu_speaker>(stereo), std::span<const tegu_speaker>(surround_5_1), std::span<const tegu_speaker>(surround_7_1_4)}) {
		std::vector<double> m = mix_matrix(in, out, {});
		for (size_t o = 0; o < out.size(); o++)
			CHECK(m[o * 3 + 2] == 0);
	}
}

void downmix_and_binaural_play_on_the_front_pair() {
	CHECK(same(weight(downmix, DL, surround_5_1, FL), 1));
	CHECK(same(weight(binaural, BIR, stereo, FR), 1));
	CHECK(same(weight(binaural, BIR, stereo, FL), 0));
}

void a_mix_of_one_speaker_each_copies() {
	speaker_layout own_order = {BR, FC, LFE, FL, BL, FR};
	channel_mix mix(own_order, surround_5_1, {});
	const float in[6] = {1, 2, 3, 4, 5, 6};
	float out[6] = {};
	mix.apply(in, 1, out);
	const float expected[6] = {4, 6, 2, 3, 5, 1};
	CHECK(std::equal(out, out + 6, expected));
}

void a_downmix_adds_its_channels() {
	channel_mix mix(surround_5_1, stereo, {});
	const float in[6] = {1, 2, 3, 4, 5, 6}; // FL FR FC LFE BL BR
	float out[2] = {};
	mix.apply(in, 1, out);
	CHECK(std::fabs(out[0] - float(1 + r * 3 + r * 5)) < 1e-6f);
	CHECK(std::fabs(out[1] - float(2 + r * 3 + r * 6)) < 1e-6f);
}

void prevent_clipping_keeps_every_row_sum_at_most_one() {
	const named_layout targets[] = {{"mono", mono}, {"stereo", stereo}, {"5.1", surround_5_1}, {"7.1", surround_7_1}};
	const mix_options cases[] = {
		{downmix_levels{}, true, upmix_mode::off, 0, false},
		{downmix_levels{1.0, 1.0, 1.0, 1.0}, true, upmix_mode::off, 0, false},
		{downmix_levels{}, true, upmix_mode::copy, 0, false},
		{downmix_levels{}, true, upmix_mode::matrix, 0, false},
		{downmix_levels{}, true, upmix_mode::off, 0, true},
	};
	for (const mix_options& opt : cases) {
		for (const named_layout& in : named) {
			for (const named_layout& out : targets) {
				std::vector<double> m = mix_matrix(in.speakers, out.speakers, opt);
				for (size_t o = 0; o < out.speakers.size(); o++) {
					double sum = 0;
					for (size_t i = 0; i < in.speakers.size(); i++)
						sum += std::fabs(m[o * in.speakers.size() + i]);
					CHECK(sum <= 1.0 + 1e-12);
					if (sum > 1.0 + 1e-12)
						std::fprintf(stderr, "  %.*s to %.*s row %zu sum=%g\n", int(in.name.size()), in.name.data(), int(out.name.size()), out.name.data(), o, sum);
				}
			}
		}
	}

	// Uniform scaling preserves relative speaker levels (e.g. 5.1 -> 3.1 scales FC/LFE along with FL/FR)
	mix_options clipped;
	clipped.prevent_clipping = true;
	std::vector<double> m = mix_matrix(surround_5_1, surround_3_1, clipped);
	double expected_scale = 1.0 / (1.0 + r); // FL row had FL(1) + BL(r)
	CHECK(same(m[0 * 6 + 0], expected_scale));
	CHECK(same(m[2 * 6 + 2], expected_scale));
}

// A level counts for the speakers a channel folds into at it: stereo takes all four, 5.1 has a
// center and an LFE of its own and folds heights at the height level, and mono folds everything
void the_levels_in_use_follow_the_speakers() {
	levels_in_use two = downmix_levels_in_use(stereo, false);
	CHECK(two.center && two.surround && two.height && two.lfe);
	levels_in_use six = downmix_levels_in_use(surround_5_1, false);
	CHECK(!six.center && !six.lfe && six.height);
	levels_in_use to_mono = downmix_levels_in_use(surround_5_1, true);
	CHECK(to_mono.center && to_mono.surround && to_mono.height && to_mono.lfe);
}

void upmix_off_by_default_and_copy_places_front_channels() {
	// Default options leave upmix off, so extra speakers stay silent
	mix_options defaults;
	CHECK(defaults.upmix == upmix_mode::off);
	for (std::span<const tegu_speaker> out : {std::span<const tegu_speaker>(surround_5_1), std::span<const tegu_speaker>(surround_7_1)}) {
		std::vector<double> m = mix_matrix(stereo, out, defaults);
		CHECK(same(m[0 * 2 + 0], 1) && same(m[0 * 2 + 1], 0));
		CHECK(same(m[1 * 2 + 0], 0) && same(m[1 * 2 + 1], 1));
		for (size_t o = 2; o < out.size(); o++)
			CHECK(same(m[o * 2 + 0], 0) && same(m[o * 2 + 1], 0));
	}

	// Copy to 5.1: FL/BL = L, FR/BR = R, FC = 0.5*(L+R), LFE = 0
	mix_options copy;
	copy.upmix = upmix_mode::copy;
	{
		std::vector<double> m = mix_matrix(stereo, surround_5_1, copy);
		CHECK(same(m[0 * 2 + 0], 1) && same(m[0 * 2 + 1], 0));     // FL
		CHECK(same(m[1 * 2 + 0], 0) && same(m[1 * 2 + 1], 1));     // FR
		CHECK(same(m[2 * 2 + 0], 0.5) && same(m[2 * 2 + 1], 0.5)); // FC
		CHECK(same(m[3 * 2 + 0], 0) && same(m[3 * 2 + 1], 0));     // LFE
		CHECK(same(m[4 * 2 + 0], 1) && same(m[4 * 2 + 1], 0));     // BL
		CHECK(same(m[5 * 2 + 0], 0) && same(m[5 * 2 + 1], 1));     // BR
	}

	// Copy to 7.1: FL/BL/SL = L, FR/BR/SR = R, FC = 0.5*(L+R), LFE = 0
	{
		std::vector<double> m = mix_matrix(stereo, surround_7_1, copy);
		CHECK(same(m[4 * 2 + 0], 1) && same(m[4 * 2 + 1], 0)); // BL
		CHECK(same(m[5 * 2 + 0], 0) && same(m[5 * 2 + 1], 1)); // BR
		CHECK(same(m[6 * 2 + 0], 1) && same(m[6 * 2 + 1], 0)); // SL
		CHECK(same(m[7 * 2 + 0], 0) && same(m[7 * 2 + 1], 1)); // SR
	}

	// Downmix layout gets Matrix whenever upmix isn't off; binaural never upmixes
	CHECK(effective_upmix(downmix, surround_5_1, upmix_mode::off, false) == upmix_mode::off);
	CHECK(effective_upmix(downmix, surround_5_1, upmix_mode::copy, false) == upmix_mode::matrix);
	CHECK(effective_upmix(downmix, surround_5_1, upmix_mode::matrix, false) == upmix_mode::matrix);
	CHECK(effective_upmix(binaural, surround_5_1, upmix_mode::copy, false) == upmix_mode::off);
	CHECK(effective_upmix(binaural, surround_5_1, upmix_mode::matrix, false) == upmix_mode::off);
}

// Passive Dolby Surround encoding: Lt = L + r*C + r*S, Rt = R + r*C - r*S
// Published passive decoder: C' = r*(Lt + Rt), S' = delay_20ms(bpf_100Hz_7kHz(r*(Lt - Rt)))
void matrix_upmix_recovers_center_and_delayed_bandlimited_surround() {
	constexpr int rate = 48000;
	constexpr size_t delay_samples = size_t(rate / 50); // 20 ms = 960 samples
	mix_options matrix_opt;
	matrix_opt.upmix = upmix_mode::matrix;

	// Pure center signal (1 kHz): Lt = r*C, Rt = r*C -> FC = 1.0*C, surrounds = 0
	{
		channel_mix mix(stereo, surround_5_1, matrix_opt, rate);
		constexpr size_t frames = 4800;
		std::vector<float> in(frames * 2), out(frames * 6);
		double w = 2.0 * std::numbers::pi * 1000.0 / rate;
		for (size_t n = 0; n < frames; n++) {
			float c = float(std::sin(w * n));
			in[n * 2 + 0] = float(r * c);
			in[n * 2 + 1] = float(r * c);
		}
		mix.apply(in.data(), frames, out.data());
		double fc_err = 0, sur_max = 0;
		for (size_t n = 0; n < frames; n++) {
			float c = float(std::sin(w * n));
			fc_err = std::max(fc_err, std::fabs(double(out[n * 6 + 2]) - c));
			sur_max = std::max(sur_max, std::fabs(double(out[n * 6 + 4])));
			sur_max = std::max(sur_max, std::fabs(double(out[n * 6 + 5])));
		}
		CHECK(fc_err < 1e-5);
		CHECK(sur_max < 1e-6);
	}

	// Pure surround burst (1 kHz) starting at frame 500: Lt = r*S, Rt = -r*S
	// FC stays 0; BL and BR stay silent for 20 ms, then emerge at 1/sqrt(2) (~0.7071) each
	{
		// Also verifies downmix layout gets Matrix even when upmix == copy
		mix_options copy_opt;
		copy_opt.upmix = upmix_mode::copy;
		channel_mix mix(downmix, surround_5_1, copy_opt, rate);
		constexpr size_t start = 500;
		constexpr size_t frames = 9600;
		std::vector<float> in(frames * 2, 0.0f), out(frames * 6, 0.0f);
		double w = 2.0 * std::numbers::pi * 1000.0 / rate;
		for (size_t n = start; n < frames; n++) {
			float s = float(std::sin(w * double(n - start)));
			in[n * 2 + 0] = float(r * s);
			in[n * 2 + 1] = float(-r * s);
		}
		mix.apply(in.data(), frames, out.data());

		// Center stays silent throughout
		double fc_max = 0;
		for (size_t n = 0; n < frames; n++)
			fc_max = std::max(fc_max, std::fabs(double(out[n * 6 + 2])));
		CHECK(fc_max < 1e-6);

		// Surround stays completely silent until start + delay_samples (20 ms)
		double before_delay = 0;
		for (size_t n = 0; n < start + delay_samples; n++)
			before_delay = std::max(before_delay, std::fabs(double(out[n * 6 + 4])));
		CHECK(before_delay < 1e-6);

		// Surround starts right at start + delay_samples (within 2 samples since sin(0)==0)
		double right_after = 0;
		for (size_t n = start + delay_samples; n < start + delay_samples + 16; n++)
			right_after = std::max(right_after, std::fabs(double(out[n * 6 + 4])));
		CHECK(right_after > 0.1);

		// Steady-state RMS on BL and BR equals 1/sqrt(2) * RMS(sine) within passband accuracy
		double bl_sq = 0, br_sq = 0;
		size_t count = frames - 4800;
		for (size_t n = 4800; n < frames; n++) {
			bl_sq += double(out[n * 6 + 4]) * out[n * 6 + 4];
			br_sq += double(out[n * 6 + 5]) * out[n * 6 + 5];
		}
		double unit_rms = std::sqrt(0.5);
		double bl_gain = std::sqrt(bl_sq / count) / unit_rms;
		double br_gain = std::sqrt(br_sq / count) / unit_rms;
		CHECK(std::fabs(bl_gain - r) < 0.02);
		CHECK(std::fabs(br_gain - r) < 0.02);

		// Reset clears the 20 ms delay buffer
		mix.reset();
		std::vector<float> silence(delay_samples * 2, 0.0f), after_reset(delay_samples * 6, 0.0f);
		mix.apply(silence.data(), delay_samples, after_reset.data());
		CHECK(std::ranges::all_of(after_reset, [](float v) { return v == 0.0f; }));
	}

	// The surround band is 100 Hz to 7 kHz between -3 dB corners. Each corner is a second-order
	// Butterworth section made by the bilinear transform, so its gain at f is the analog prototype's at
	// the warped frequency fc * tan(pi f / rate) / tan(pi fc / rate).
	auto band_gain = [&](double freq_hz) {
		auto warped = [&](double fc) { return std::tan(std::numbers::pi * freq_hz / rate) / std::tan(std::numbers::pi * fc / rate); };
		double hp = std::pow(warped(100.0), 2) / std::sqrt(1 + std::pow(warped(100.0), 4));
		double lp = 1 / std::sqrt(1 + std::pow(warped(7000.0), 4));
		return hp * lp;
	};
	auto surround_gain_at = [&](double freq_hz) {
		channel_mix mix(stereo, surround_4_0, matrix_opt, rate); // 1 surround (BC), unity passband gain
		constexpr size_t frames = 24000;
		std::vector<float> in(frames * 2), out(frames * 4);
		double w = 2.0 * std::numbers::pi * freq_hz / rate;
		for (size_t n = 0; n < frames; n++) {
			float s = float(std::sin(w * n));
			in[n * 2 + 0] = float(r * s);
			in[n * 2 + 1] = float(-r * s);
		}
		mix.apply(in.data(), frames, out.data());
		double bc_sq = 0;
		size_t settle = frames / 2;
		for (size_t n = settle; n < frames; n++)
			bc_sq += double(out[n * 4 + 3]) * out[n * 4 + 3];
		return std::sqrt(bc_sq / (frames - settle)) / std::sqrt(0.5);
	};
	for (double freq : {30.0, 100.0, 1000.0, 7000.0, 15000.0}) {
		double gain = surround_gain_at(freq);
		CHECK(std::fabs(gain / band_gain(freq) - 1) < 0.01);
		if (std::fabs(gain / band_gain(freq) - 1) >= 0.01)
			std::fprintf(stderr, "  surround at %g Hz: %g, expected %g\n", freq, gain, band_gain(freq));
	}
}

// Four sources through the passive encoder, Lt = L + r C + r S and Rt = R + r C - r S, come out of
// the passive decoder as L' = Lt, R' = Rt and C' = r (Lt + Rt)
void matrix_upmix_decodes_the_passive_equations() {
	constexpr int rate = 48000;
	constexpr size_t frames = 4800;
	mix_options matrix_opt;
	matrix_opt.upmix = upmix_mode::matrix;
	channel_mix mix(stereo, surround_5_1, matrix_opt, rate);

	auto tone = [&](double hz, size_t n) { return std::sin(2.0 * std::numbers::pi * hz * double(n) / rate); };
	std::vector<float> in(frames * 2), out(frames * 6);
	std::vector<double> lt(frames), rt(frames);
	for (size_t n = 0; n < frames; n++) {
		double l = 0.3 * tone(500, n), right = 0.25 * tone(700, n), c = 0.2 * tone(900, n), s = 0.15 * tone(1100, n);
		lt[n] = l + r * c + r * s;
		rt[n] = right + r * c - r * s;
		in[n * 2] = float(lt[n]);
		in[n * 2 + 1] = float(rt[n]);
	}
	mix.apply(in.data(), frames, out.data());

	double worst = 0;
	for (size_t n = 0; n < frames; n++) {
		worst = std::max(worst, std::fabs(out[n * 6 + 0] - lt[n]));
		worst = std::max(worst, std::fabs(out[n * 6 + 1] - rt[n]));
		worst = std::max(worst, std::fabs(out[n * 6 + 2] - r * (lt[n] + rt[n])));
		worst = std::max(worst, std::fabs(double(out[n * 6 + 3])));
	}
	CHECK(worst < 1e-6);
}

void balance_and_mono_give_expected_gains() {
	// Balance attenuates the opposite side linearly while leaving center/LFE untouched
	{
		mix_options left;
		left.balance = -50;
		std::vector<double> m = mix_matrix(surround_5_1, surround_5_1, left);
		CHECK(same(m[0 * 6 + 0], 1.0)); // FL
		CHECK(same(m[1 * 6 + 1], 0.5)); // FR
		CHECK(same(m[2 * 6 + 2], 1.0)); // FC
		CHECK(same(m[3 * 6 + 3], 1.0)); // LFE
		CHECK(same(m[4 * 6 + 4], 1.0)); // BL
		CHECK(same(m[5 * 6 + 5], 0.5)); // BR

		mix_options hard_right;
		hard_right.balance = 100;
		std::vector<double> mr = mix_matrix(stereo, stereo, hard_right);
		CHECK(same(mr[0 * 2 + 0], 0.0));
		CHECK(same(mr[1 * 2 + 1], 1.0));
	}

	// Mono mixes all channels into each full-range speaker identically
	{
		mix_options mono_opt;
		mono_opt.mono = true;
		std::vector<double> m = mix_matrix(stereo, stereo, mono_opt);
		CHECK(same(m[0 * 2 + 0], r) && same(m[0 * 2 + 1], r));
		CHECK(same(m[1 * 2 + 0], r) && same(m[1 * 2 + 1], r));

		// With prevent clipping on, stereo mono folds down to 0.5 + 0.5
		mono_opt.prevent_clipping = true;
		std::vector<double> mc = mix_matrix(stereo, stereo, mono_opt);
		CHECK(same(mc[0 * 2 + 0], 0.5) && same(mc[0 * 2 + 1], 0.5));
		CHECK(same(mc[1 * 2 + 0], 0.5) && same(mc[1 * 2 + 1], 0.5));

		// Mono + hard-left balance puts full mono mix on left and silences right
		mono_opt.balance = -100;
		std::vector<double> ml = mix_matrix(stereo, stereo, mono_opt);
		CHECK(same(ml[0 * 2 + 0], 0.5) && same(ml[0 * 2 + 1], 0.5));
		CHECK(same(ml[1 * 2 + 0], 0.0) && same(ml[1 * 2 + 1], 0.0));
	}
}

}

int main() {
	const test::test_case tests[] = {
		{"each_named_layout_mixes_as_swresample_does", each_named_layout_mixes_as_swresample_does},
		{"other_positions_follow_bs2127", other_positions_follow_bs2127},
		{"side_surround_and_surround_direct_fold_alike", side_surround_and_surround_direct_fold_alike},
		{"a_channel_of_unknown_position_is_silent_everywhere", a_channel_of_unknown_position_is_silent_everywhere},
		{"downmix_and_binaural_play_on_the_front_pair", downmix_and_binaural_play_on_the_front_pair},
		{"a_mix_of_one_speaker_each_copies", a_mix_of_one_speaker_each_copies},
		{"a_downmix_adds_its_channels", a_downmix_adds_its_channels},
		{"prevent_clipping_keeps_every_row_sum_at_most_one", prevent_clipping_keeps_every_row_sum_at_most_one},
		{"the_levels_in_use_follow_the_speakers", the_levels_in_use_follow_the_speakers},
		{"upmix_off_by_default_and_copy_places_front_channels", upmix_off_by_default_and_copy_places_front_channels},
		{"matrix_upmix_recovers_center_and_delayed_bandlimited_surround", matrix_upmix_recovers_center_and_delayed_bandlimited_surround},
		{"matrix_upmix_decodes_the_passive_equations", matrix_upmix_decodes_the_passive_equations},
		{"balance_and_mono_give_expected_gains", balance_and_mono_give_expected_gains},
	};
	return test::run_tests(tests);
}
