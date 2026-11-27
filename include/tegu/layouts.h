#pragma once

// The channel layouts the player names, as the speakers of each channel in order, for
// tegu_media::speakers. Their names are the ones FFmpeg gives them.

#include <tegu/abi.h>

#include <array>
#include <span>
#include <string_view>

namespace tegu::layouts {

// The speakers by their short names, for a plugin that lists its own order
inline constexpr tegu_speaker FL = TEGU_SPEAKER_FRONT_LEFT;
inline constexpr tegu_speaker FR = TEGU_SPEAKER_FRONT_RIGHT;
inline constexpr tegu_speaker FC = TEGU_SPEAKER_FRONT_CENTER;
inline constexpr tegu_speaker LFE = TEGU_SPEAKER_LOW_FREQUENCY;
inline constexpr tegu_speaker BL = TEGU_SPEAKER_BACK_LEFT;
inline constexpr tegu_speaker BR = TEGU_SPEAKER_BACK_RIGHT;
inline constexpr tegu_speaker FLC = TEGU_SPEAKER_FRONT_LEFT_OF_CENTER;
inline constexpr tegu_speaker FRC = TEGU_SPEAKER_FRONT_RIGHT_OF_CENTER;
inline constexpr tegu_speaker BC = TEGU_SPEAKER_BACK_CENTER;
inline constexpr tegu_speaker SL = TEGU_SPEAKER_SIDE_LEFT;
inline constexpr tegu_speaker SR = TEGU_SPEAKER_SIDE_RIGHT;
inline constexpr tegu_speaker TC = TEGU_SPEAKER_TOP_CENTER;
inline constexpr tegu_speaker TFL = TEGU_SPEAKER_TOP_FRONT_LEFT;
inline constexpr tegu_speaker TFC = TEGU_SPEAKER_TOP_FRONT_CENTER;
inline constexpr tegu_speaker TFR = TEGU_SPEAKER_TOP_FRONT_RIGHT;
inline constexpr tegu_speaker TBL = TEGU_SPEAKER_TOP_BACK_LEFT;
inline constexpr tegu_speaker TBC = TEGU_SPEAKER_TOP_BACK_CENTER;
inline constexpr tegu_speaker TBR = TEGU_SPEAKER_TOP_BACK_RIGHT;
inline constexpr tegu_speaker DL = TEGU_SPEAKER_DOWNMIX_LEFT;
inline constexpr tegu_speaker DR = TEGU_SPEAKER_DOWNMIX_RIGHT;
inline constexpr tegu_speaker WL = TEGU_SPEAKER_WIDE_LEFT;
inline constexpr tegu_speaker WR = TEGU_SPEAKER_WIDE_RIGHT;
inline constexpr tegu_speaker LFE2 = TEGU_SPEAKER_LOW_FREQUENCY_2;
inline constexpr tegu_speaker TSL = TEGU_SPEAKER_TOP_SIDE_LEFT;
inline constexpr tegu_speaker TSR = TEGU_SPEAKER_TOP_SIDE_RIGHT;
inline constexpr tegu_speaker BFC = TEGU_SPEAKER_BOTTOM_FRONT_CENTER;
inline constexpr tegu_speaker BFL = TEGU_SPEAKER_BOTTOM_FRONT_LEFT;
inline constexpr tegu_speaker BFR = TEGU_SPEAKER_BOTTOM_FRONT_RIGHT;
inline constexpr tegu_speaker BIL = TEGU_SPEAKER_BINAURAL_LEFT;
inline constexpr tegu_speaker BIR = TEGU_SPEAKER_BINAURAL_RIGHT;

inline constexpr std::array mono = {FC};
inline constexpr std::array stereo = {FL, FR};
inline constexpr std::array surround_2_1 = {FL, FR, LFE};
inline constexpr std::array surround_3_0 = {FL, FR, FC};
inline constexpr std::array surround_3_0_back = {FL, FR, BC};
inline constexpr std::array surround_4_0 = {FL, FR, FC, BC};
inline constexpr std::array quad = {FL, FR, BL, BR};
inline constexpr std::array quad_side = {FL, FR, SL, SR};
inline constexpr std::array surround_3_1 = {FL, FR, FC, LFE};
inline constexpr std::array surround_4_1 = {FL, FR, FC, LFE, BC};
inline constexpr std::array surround_5_0 = {FL, FR, FC, BL, BR};
inline constexpr std::array surround_5_0_side = {FL, FR, FC, SL, SR};
inline constexpr std::array surround_5_1 = {FL, FR, FC, LFE, BL, BR};
inline constexpr std::array surround_5_1_side = {FL, FR, FC, LFE, SL, SR};
inline constexpr std::array surround_6_0 = {FL, FR, FC, BC, SL, SR};
inline constexpr std::array surround_6_0_front = {FL, FR, FLC, FRC, SL, SR};
inline constexpr std::array surround_3_1_2 = {FL, FR, FC, LFE, TFL, TFR};
inline constexpr std::array hexagonal = {FL, FR, FC, BL, BR, BC};
inline constexpr std::array surround_6_1 = {FL, FR, FC, LFE, BC, SL, SR};
inline constexpr std::array surround_6_1_back = {FL, FR, FC, LFE, BL, BR, BC};
inline constexpr std::array surround_6_1_front = {FL, FR, LFE, FLC, FRC, SL, SR};
inline constexpr std::array surround_7_0 = {FL, FR, FC, BL, BR, SL, SR};
inline constexpr std::array surround_7_0_front = {FL, FR, FC, FLC, FRC, SL, SR};
inline constexpr std::array surround_7_1 = {FL, FR, FC, LFE, BL, BR, SL, SR};
inline constexpr std::array surround_7_1_wide = {FL, FR, FC, LFE, BL, BR, FLC, FRC};
inline constexpr std::array surround_7_1_wide_side = {FL, FR, FC, LFE, FLC, FRC, SL, SR};
inline constexpr std::array surround_5_1_2 = {FL, FR, FC, LFE, SL, SR, TFL, TFR};
inline constexpr std::array surround_5_1_2_back = {FL, FR, FC, LFE, BL, BR, TFL, TFR};
inline constexpr std::array octagonal = {FL, FR, FC, BL, BR, BC, SL, SR};
inline constexpr std::array cube = {FL, FR, BL, BR, TFL, TFR, TBL, TBR};
inline constexpr std::array surround_5_1_4 = {FL, FR, FC, LFE, SL, SR, TFL, TFR, TBL, TBR};
inline constexpr std::array surround_7_1_2 = {FL, FR, FC, LFE, BL, BR, SL, SR, TFL, TFR};
inline constexpr std::array surround_7_1_4 = {FL, FR, FC, LFE, BL, BR, SL, SR, TFL, TFR, TBL, TBR};
inline constexpr std::array surround_7_2_3 = {FL, FR, FC, LFE, BL, BR, SL, SR, TFL, TFR, TBC, LFE2};
inline constexpr std::array surround_9_1_4 = {FL, FR, FC, LFE, BL, BR, FLC, FRC, SL, SR, TFL, TFR, TBL, TBR};
inline constexpr std::array surround_9_1_6 = {FL, FR, FC, LFE, BL, BR, FLC, FRC, SL, SR, TFL, TFR, TBL, TBR, TSL, TSR};
inline constexpr std::array hexadecagonal = {FL, FR, FC, BL, BR, BC, SL, SR, TFL, TFC, TFR, TBL, TBC, TBR, WL, WR};
inline constexpr std::array binaural = {BIL, BIR};
inline constexpr std::array downmix = {DL, DR};
inline constexpr std::array surround_22_2 = {FL, FR, FC, LFE, BL, BR, FLC, FRC, BC, SL, SR, TC, TFL, TFC, TFR, TBL, TBC, TBR, LFE2, TSL, TSR, BFC, BFL, BFR};

// The WAVEFORMATEXTENSIBLE channel mask of the speakers, or 0 for speakers a mask can't say, which
// come out of the order of its bits or have no bit
constexpr uint32_t channel_mask(std::span<const tegu_speaker> speakers) {
	uint32_t mask = 0;
	int last = -1;
	for (tegu_speaker s : speakers) {
		int speaker = s;
		if (speaker <= last || speaker > TEGU_SPEAKER_TOP_BACK_RIGHT)
			return 0;
		mask |= 1u << speaker;
		last = speaker;
	}
	return mask;
}

// A layout with its name
struct named_layout {
	std::string_view name;
	std::span<const tegu_speaker> speakers;
};

inline constexpr named_layout named[] = {
	{"mono", mono},
	{"stereo", stereo},
	{"2.1", surround_2_1},
	{"3.0", surround_3_0},
	{"3.0(back)", surround_3_0_back},
	{"4.0", surround_4_0},
	{"quad", quad},
	{"quad(side)", quad_side},
	{"3.1", surround_3_1},
	{"4.1", surround_4_1},
	{"5.0", surround_5_0},
	{"5.0(side)", surround_5_0_side},
	{"5.1", surround_5_1},
	{"5.1(side)", surround_5_1_side},
	{"6.0", surround_6_0},
	{"6.0(front)", surround_6_0_front},
	{"3.1.2", surround_3_1_2},
	{"hexagonal", hexagonal},
	{"6.1", surround_6_1},
	{"6.1(back)", surround_6_1_back},
	{"6.1(front)", surround_6_1_front},
	{"7.0", surround_7_0},
	{"7.0(front)", surround_7_0_front},
	{"7.1", surround_7_1},
	{"7.1(wide)", surround_7_1_wide},
	{"7.1(wide-side)", surround_7_1_wide_side},
	{"5.1.2", surround_5_1_2},
	{"5.1.2(back)", surround_5_1_2_back},
	{"octagonal", octagonal},
	{"cube", cube},
	{"5.1.4", surround_5_1_4},
	{"7.1.2", surround_7_1_2},
	{"7.1.4", surround_7_1_4},
	{"7.2.3", surround_7_2_3},
	{"9.1.4", surround_9_1_4},
	{"9.1.6", surround_9_1_6},
	{"hexadecagonal", hexadecagonal},
	{"binaural", binaural},
	{"downmix", downmix},
	{"22.2", surround_22_2},
};

}
