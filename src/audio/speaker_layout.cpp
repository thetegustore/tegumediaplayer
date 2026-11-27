#include "audio/speaker_layout.hpp"

#include <tegu/layouts.h>

#include <algorithm>

namespace tegu {

namespace {

struct speaker_name {
	tegu_speaker speaker;
	std::string_view name;
};

constexpr speaker_name speaker_names[] = {
	{TEGU_SPEAKER_FRONT_LEFT, "FL"},
	{TEGU_SPEAKER_FRONT_RIGHT, "FR"},
	{TEGU_SPEAKER_FRONT_CENTER, "FC"},
	{TEGU_SPEAKER_LOW_FREQUENCY, "LFE"},
	{TEGU_SPEAKER_BACK_LEFT, "BL"},
	{TEGU_SPEAKER_BACK_RIGHT, "BR"},
	{TEGU_SPEAKER_FRONT_LEFT_OF_CENTER, "FLC"},
	{TEGU_SPEAKER_FRONT_RIGHT_OF_CENTER, "FRC"},
	{TEGU_SPEAKER_BACK_CENTER, "BC"},
	{TEGU_SPEAKER_SIDE_LEFT, "SL"},
	{TEGU_SPEAKER_SIDE_RIGHT, "SR"},
	{TEGU_SPEAKER_TOP_CENTER, "TC"},
	{TEGU_SPEAKER_TOP_FRONT_LEFT, "TFL"},
	{TEGU_SPEAKER_TOP_FRONT_CENTER, "TFC"},
	{TEGU_SPEAKER_TOP_FRONT_RIGHT, "TFR"},
	{TEGU_SPEAKER_TOP_BACK_LEFT, "TBL"},
	{TEGU_SPEAKER_TOP_BACK_CENTER, "TBC"},
	{TEGU_SPEAKER_TOP_BACK_RIGHT, "TBR"},
	{TEGU_SPEAKER_DOWNMIX_LEFT, "DL"},
	{TEGU_SPEAKER_DOWNMIX_RIGHT, "DR"},
	{TEGU_SPEAKER_WIDE_LEFT, "WL"},
	{TEGU_SPEAKER_WIDE_RIGHT, "WR"},
	{TEGU_SPEAKER_SURROUND_DIRECT_LEFT, "SDL"},
	{TEGU_SPEAKER_SURROUND_DIRECT_RIGHT, "SDR"},
	{TEGU_SPEAKER_LOW_FREQUENCY_2, "LFE2"},
	{TEGU_SPEAKER_TOP_SIDE_LEFT, "TSL"},
	{TEGU_SPEAKER_TOP_SIDE_RIGHT, "TSR"},
	{TEGU_SPEAKER_BOTTOM_FRONT_CENTER, "BFC"},
	{TEGU_SPEAKER_BOTTOM_FRONT_LEFT, "BFL"},
	{TEGU_SPEAKER_BOTTOM_FRONT_RIGHT, "BFR"},
	{TEGU_SPEAKER_SIDE_SURROUND_LEFT, "SSL"},
	{TEGU_SPEAKER_SIDE_SURROUND_RIGHT, "SSR"},
	{TEGU_SPEAKER_TOP_SURROUND_LEFT, "TTL"},
	{TEGU_SPEAKER_TOP_SURROUND_RIGHT, "TTR"},
	{TEGU_SPEAKER_BINAURAL_LEFT, "BIL"},
	{TEGU_SPEAKER_BINAURAL_RIGHT, "BIR"},
};

constexpr int mask_bits = TEGU_SPEAKER_TOP_BACK_RIGHT + 1;

}

tegu_speaker speaker_of_number(int64_t number) {
	for (const speaker_name& s : speaker_names) {
		if (s.speaker == number)
			return s.speaker;
	}
	return TEGU_SPEAKER_UNKNOWN;
}

speaker_layout speakers_of_mask(uint32_t mask) {
	speaker_layout speakers;
	for (int bit = 0; bit < mask_bits; bit++) {
		if (mask & (1u << bit))
			speakers.push_back(tegu_speaker(bit));
	}
	return speakers;
}

speaker_layout usual_layout(int channels) {
	std::span<const tegu_speaker> usual;
	switch (channels) {
	case 1: usual = layouts::mono; break;
	case 2: usual = layouts::stereo; break;
	case 3: usual = layouts::surround_2_1; break;
	case 4: usual = layouts::surround_4_0; break;
	case 5: usual = layouts::surround_5_0; break;
	case 6: usual = layouts::surround_5_1; break;
	case 7: usual = layouts::surround_6_1; break;
	case 8: usual = layouts::surround_7_1; break;
	case 10: usual = layouts::surround_5_1_4; break;
	case 12: usual = layouts::surround_7_1_4; break;
	case 14: usual = layouts::surround_9_1_4; break;
	case 16: usual = layouts::surround_9_1_6; break;
	case 24: usual = layouts::surround_22_2; break;
	default: return speaker_layout(size_t(std::max(channels, 0)), TEGU_SPEAKER_UNKNOWN);
	}
	return speaker_layout(usual.begin(), usual.end());
}

std::string_view layout_name(std::span<const tegu_speaker> speakers) {
	speaker_layout sorted(speakers.begin(), speakers.end());
	std::ranges::sort(sorted);
	for (const layouts::named_layout& l : layouts::named) {
		speaker_layout named(l.speakers.begin(), l.speakers.end());
		std::ranges::sort(named);
		if (named == sorted)
			return l.name;
	}
	return {};
}

speaker_layout layout_of_name(std::string_view name) {
	for (const layouts::named_layout& l : layouts::named) {
		if (l.name == name)
			return speaker_layout(l.speakers.begin(), l.speakers.end());
	}
	return {};
}

std::string describe_layout(std::span<const tegu_speaker> speakers) {
	std::string_view name = layout_name(speakers);
	if (!name.empty())
		return std::string(name);
	std::string text;
	for (tegu_speaker s : speakers) {
		if (!text.empty())
			text += ' ';
		text += speaker_short_name(s);
	}
	return text;
}

std::string_view speaker_short_name(tegu_speaker speaker) {
	for (const speaker_name& s : speaker_names) {
		if (s.speaker == speaker)
			return s.name;
	}
	return "unknown";
}

bool has_position(tegu_speaker speaker) {
	return speaker != TEGU_SPEAKER_UNKNOWN;
}

int speaker_side(tegu_speaker speaker) {
	switch (speaker) {
	case TEGU_SPEAKER_FRONT_LEFT:
	case TEGU_SPEAKER_BACK_LEFT:
	case TEGU_SPEAKER_FRONT_LEFT_OF_CENTER:
	case TEGU_SPEAKER_SIDE_LEFT:
	case TEGU_SPEAKER_TOP_FRONT_LEFT:
	case TEGU_SPEAKER_TOP_BACK_LEFT:
	case TEGU_SPEAKER_DOWNMIX_LEFT:
	case TEGU_SPEAKER_WIDE_LEFT:
	case TEGU_SPEAKER_SURROUND_DIRECT_LEFT:
	case TEGU_SPEAKER_TOP_SIDE_LEFT:
	case TEGU_SPEAKER_BOTTOM_FRONT_LEFT:
	case TEGU_SPEAKER_SIDE_SURROUND_LEFT:
	case TEGU_SPEAKER_TOP_SURROUND_LEFT:
	case TEGU_SPEAKER_BINAURAL_LEFT:
		return -1;
	case TEGU_SPEAKER_FRONT_RIGHT:
	case TEGU_SPEAKER_BACK_RIGHT:
	case TEGU_SPEAKER_FRONT_RIGHT_OF_CENTER:
	case TEGU_SPEAKER_SIDE_RIGHT:
	case TEGU_SPEAKER_TOP_FRONT_RIGHT:
	case TEGU_SPEAKER_TOP_BACK_RIGHT:
	case TEGU_SPEAKER_DOWNMIX_RIGHT:
	case TEGU_SPEAKER_WIDE_RIGHT:
	case TEGU_SPEAKER_SURROUND_DIRECT_RIGHT:
	case TEGU_SPEAKER_TOP_SIDE_RIGHT:
	case TEGU_SPEAKER_BOTTOM_FRONT_RIGHT:
	case TEGU_SPEAKER_SIDE_SURROUND_RIGHT:
	case TEGU_SPEAKER_TOP_SURROUND_RIGHT:
	case TEGU_SPEAKER_BINAURAL_RIGHT:
		return 1;
	default:
		return 0;
	}
}

speaker_layout resolve_output_speakers(std::span<const tegu_speaker> reported, std::string_view chosen_name) {
	if (chosen_name.empty())
		return speaker_layout(reported.begin(), reported.end());
	speaker_layout chosen = layout_of_name(chosen_name);
	if (chosen.empty())
		return speaker_layout(reported.begin(), reported.end());
	if (chosen.size() == reported.size())
		return chosen;
	if (chosen.size() < reported.size()) {
		// When every chosen speaker exists on the reported device, put each on its reported channel
		// and leave the remaining device channels silent. Otherwise place them from channel 0 on.
		speaker_layout mapped(reported.size(), TEGU_SPEAKER_UNKNOWN);
		bool all_found = true;
		for (tegu_speaker s : chosen) {
			auto it = std::ranges::find(reported, s);
			if (it == reported.end()) {
				all_found = false;
				break;
			}
			mapped[size_t(it - reported.begin())] = s;
		}
		if (all_found)
			return mapped;
		chosen.resize(reported.size(), TEGU_SPEAKER_UNKNOWN);
		return chosen;
	}
	chosen.resize(reported.size());
	return chosen;
}

}
