// The named channel layouts and the speaker positions, against FFmpeg's and the WAVEFORMATEXTENSIBLE
// mask's

#include "audio/speaker_layout.hpp"

#include <tegu/layouts.h>

#include "ffmpeg/ffmpeg.hpp"
#include "support/check.hpp"
#include "support/run.hpp"

#include <windows.h>
#include <mmreg.h>

#include <cmath>
#include <cstdio>

using namespace tegu;

namespace {

// FFmpeg's channels of a layout, in order
speaker_layout ffmpeg_speakers(const AVChannelLayout& layout) {
	speaker_layout speakers;
	for (int i = 0; i < layout.nb_channels; i++) {
		// A layout of unspecified order has channels FFmpeg doesn't place
		AVChannel c = av_channel_layout_channel_from_index(&layout, unsigned(i));
		speakers.push_back(c < 0 || c == AV_CHAN_UNKNOWN ? TEGU_SPEAKER_UNKNOWN : tegu_speaker(c));
	}
	return speakers;
}

void each_named_layout_is_ffmpegs() {
	for (const layouts::named_layout& named : layouts::named) {
		AVChannelLayout layout = {};
		std::string name(named.name);
		bool parsed = av_channel_layout_from_string(&layout, name.c_str()) == 0;
		CHECK(parsed);
		bool same = parsed && ffmpeg_speakers(layout) == speaker_layout(named.speakers.begin(), named.speakers.end());
		CHECK(same);
		if (!same)
			std::fprintf(stderr, "  %s differs from FFmpeg's\n", name.c_str());
		av_channel_layout_uninit(&layout);
	}
}

void each_speaker_is_ffmpegs_channel_and_its_mask_bit() {
	const DWORD mask_bits[] = {SPEAKER_FRONT_LEFT, SPEAKER_FRONT_RIGHT, SPEAKER_FRONT_CENTER, SPEAKER_LOW_FREQUENCY, SPEAKER_BACK_LEFT, SPEAKER_BACK_RIGHT, SPEAKER_FRONT_LEFT_OF_CENTER, SPEAKER_FRONT_RIGHT_OF_CENTER, SPEAKER_BACK_CENTER, SPEAKER_SIDE_LEFT, SPEAKER_SIDE_RIGHT, SPEAKER_TOP_CENTER, SPEAKER_TOP_FRONT_LEFT, SPEAKER_TOP_FRONT_CENTER, SPEAKER_TOP_FRONT_RIGHT, SPEAKER_TOP_BACK_LEFT, SPEAKER_TOP_BACK_CENTER, SPEAKER_TOP_BACK_RIGHT};
	for (int bit = 0; bit < int(std::size(mask_bits)); bit++) {
		auto s = tegu_speaker(bit);
		CHECK(speakers_of_mask(mask_bits[bit]) == speaker_layout{s});
		CHECK(layouts::channel_mask(speaker_layout{s}) == mask_bits[bit]);
	}

	// Each position FFmpeg names by the short name the player gives it, and no other number
	for (int number = 0; number < 64; number++) {
		tegu_speaker s = speaker_of_number(number);
		char name[32] = {};
		bool ffmpeg_names = av_channel_name(name, sizeof(name), AVChannel(number)) > 0 && std::string_view(name).find("USR") != 0;
		CHECK(has_position(s) == ffmpeg_names);
		if (has_position(s))
			CHECK(speaker_short_name(s) == std::string_view(name));
	}
	CHECK(!has_position(speaker_of_number(TEGU_SPEAKER_UNKNOWN)));
}

void the_usual_layout_of_each_count_is_ffmpegs() {
	for (int channels = 1; channels <= 24; channels++) {
		AVChannelLayout layout = {};
		av_channel_layout_default(&layout, channels);
		CHECK(usual_layout(channels) == ffmpeg_speakers(layout));
		av_channel_layout_uninit(&layout);
	}
}

void a_layout_is_named_whatever_its_order() {
	CHECK(layout_name(layouts::surround_5_1) == "5.1");
	speaker_layout own_order = {TEGU_SPEAKER_BACK_RIGHT, TEGU_SPEAKER_FRONT_CENTER, TEGU_SPEAKER_LOW_FREQUENCY, TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_BACK_LEFT, TEGU_SPEAKER_FRONT_RIGHT};
	CHECK(describe_layout(own_order) == "5.1");
	speaker_layout unnamed = {TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_UNKNOWN};
	CHECK(layout_name(unnamed).empty());
	CHECK(describe_layout(unnamed) == "FL FR unknown");
}

// Each name gives its layout back, and a name the table lacks gives none
void a_name_gives_its_layout() {
	for (const layouts::named_layout& l : layouts::named)
		CHECK(layout_of_name(l.name) == speaker_layout(l.speakers.begin(), l.speakers.end()));
	CHECK(layout_of_name("5.1").size() == 6);
	CHECK(layout_of_name("").empty() && layout_of_name("5.2").empty());
}

void a_mask_out_of_order_or_past_its_bits_is_none() {
	CHECK(layouts::channel_mask(layouts::surround_5_1) == (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT));
	speaker_layout reversed = {TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_FRONT_LEFT};
	CHECK(layouts::channel_mask(reversed) == 0);
	CHECK(layouts::channel_mask(layouts::downmix) == 0);
}

void speaker_sides_and_output_layout_override() {
	CHECK(speaker_side(TEGU_SPEAKER_FRONT_LEFT) == -1);
	CHECK(speaker_side(TEGU_SPEAKER_BACK_LEFT) == -1);
	CHECK(speaker_side(TEGU_SPEAKER_SIDE_LEFT) == -1);
	CHECK(speaker_side(TEGU_SPEAKER_FRONT_RIGHT) == 1);
	CHECK(speaker_side(TEGU_SPEAKER_BACK_RIGHT) == 1);
	CHECK(speaker_side(TEGU_SPEAKER_SIDE_RIGHT) == 1);
	CHECK(speaker_side(TEGU_SPEAKER_FRONT_CENTER) == 0);
	CHECK(speaker_side(TEGU_SPEAKER_LOW_FREQUENCY) == 0);
	CHECK(speaker_side(TEGU_SPEAKER_UNKNOWN) == 0);

	// Empty or unknown name keeps the device's reported layout
	CHECK(resolve_output_speakers(layouts::surround_5_1_side, "") == speaker_layout(layouts::surround_5_1_side.begin(), layouts::surround_5_1_side.end()));
	CHECK(resolve_output_speakers(layouts::surround_5_1_side, "bogus") == speaker_layout(layouts::surround_5_1_side.begin(), layouts::surround_5_1_side.end()));

	// Same channel count replaces the reported layout directly
	CHECK(resolve_output_speakers(layouts::surround_5_1_side, "5.1") == speaker_layout(layouts::surround_5_1.begin(), layouts::surround_5_1.end()));
	CHECK(resolve_output_speakers(layouts::hexagonal, "5.1") == speaker_layout(layouts::surround_5_1.begin(), layouts::surround_5_1.end()));

	// Fewer channels than the device places chosen speakers on their device slots and silences the rest
	speaker_layout stereo_on_51 = {TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN};
	CHECK(resolve_output_speakers(layouts::surround_5_1, "stereo") == stereo_on_51);
	speaker_layout side_51_on_71 = {TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_FRONT_CENTER, TEGU_SPEAKER_LOW_FREQUENCY, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_SIDE_LEFT, TEGU_SPEAKER_SIDE_RIGHT};
	CHECK(resolve_output_speakers(layouts::surround_7_1, "5.1(side)") == side_51_on_71);

	// A speaker the device lacks goes to the free channel nearest to it: quad's back pair on the side
	// speakers of 5.1(side), and back center between the back pair of 7.1, to the one found first
	speaker_layout quad_on_side_51 = {TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_BACK_LEFT, TEGU_SPEAKER_BACK_RIGHT};
	CHECK(resolve_output_speakers(layouts::surround_5_1_side, "quad") == quad_on_side_51);
	speaker_layout surround_on_71 = {TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_FRONT_CENTER, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_BACK_CENTER, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN};
	CHECK(resolve_output_speakers(layouts::surround_7_1, "4.0") == surround_on_71);

	// On a device of unknown positions, the speakers it lacks take the free channels in order
	const tegu_speaker unknown_4[] = {TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN};
	speaker_layout stereo_on_unknown = {TEGU_SPEAKER_FRONT_LEFT, TEGU_SPEAKER_FRONT_RIGHT, TEGU_SPEAKER_UNKNOWN, TEGU_SPEAKER_UNKNOWN};
	CHECK(resolve_output_speakers(unknown_4, "stereo") == stereo_on_unknown);

	// A layout with more channels than the device has is ignored
	CHECK(resolve_output_speakers(layouts::stereo, "5.1") == speaker_layout(layouts::stereo.begin(), layouts::stereo.end()));
	CHECK(resolve_output_speakers(layouts::quad, "5.1(side)") == speaker_layout(layouts::quad.begin(), layouts::quad.end()));
}

void the_angle_between_directions_runs_along_the_sphere() {
	CHECK(std::fabs(angle_between({30, 0}, {-30, 0}) - 60) < 1e-9);
	CHECK(std::fabs(angle_between({170, 0}, {-170, 0}) - 20) < 1e-9);
	CHECK(std::fabs(angle_between({0, 90}, {123, 0}) - 90) < 1e-9);
	CHECK(std::fabs(angle_between({0, 0}, {180, 0}) - 180) < 1e-9);
}

}

int main() {
	const test::test_case tests[] = {
		{"each_named_layout_is_ffmpegs", each_named_layout_is_ffmpegs},
		{"each_speaker_is_ffmpegs_channel_and_its_mask_bit", each_speaker_is_ffmpegs_channel_and_its_mask_bit},
		{"the_usual_layout_of_each_count_is_ffmpegs", the_usual_layout_of_each_count_is_ffmpegs},
		{"a_layout_is_named_whatever_its_order", a_layout_is_named_whatever_its_order},
		{"a_name_gives_its_layout", a_name_gives_its_layout},
		{"a_mask_out_of_order_or_past_its_bits_is_none", a_mask_out_of_order_or_past_its_bits_is_none},
		{"speaker_sides_and_output_layout_override", speaker_sides_and_output_layout_override},
		{"the_angle_between_directions_runs_along_the_sphere", the_angle_between_directions_runs_along_the_sphere},
	};
	return test::run_tests(tests);
}
