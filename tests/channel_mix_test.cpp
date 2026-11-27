// The channel mix: swresample's matrix for the positions it knows, ITU-R BS.2127-1's rules for the
// others, and channels of unknown position left silent

#include "audio/channel_mix.hpp"

#include <tegu/layouts.h>

#include "ffmpeg/ffmpeg.hpp"
#include "support/check.hpp"
#include "support/run.hpp"

#include <climits>
#include <cmath>
#include <cstdio>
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
	std::vector<double> ours = mix_matrix(in, out, levels);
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
	std::vector<double> m = mix_matrix(in, out, levels);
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
	};
	return test::run_tests(tests);
}
