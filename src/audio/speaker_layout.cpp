#include "audio/speaker_layout.hpp"

#include <tegu/layouts.h>

#include <algorithm>
#include <cmath>
#include <numbers>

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

std::string describe_ambisonic(const ambisonic_format& ambisonic) {
	if (!ambisonic.active())
		return {};
	auto ordinal = [](int n) -> std::string {
		switch (n) {
		case 1: return "1st";
		case 2: return "2nd";
		case 3: return "3rd";
		default: return std::to_string(n) + "th";
		}
	};
	std::string_view ordering = ambisonic.ordering == TEGU_AMBISONIC_ORDER_ACN ? "ACN"
		: ambisonic.ordering == TEGU_AMBISONIC_ORDER_FUMA ? "FuMa" : "unknown";
	std::string_view norm = ambisonic.normalization == TEGU_AMBISONIC_NORM_SN3D ? "SN3D"
		: ambisonic.normalization == TEGU_AMBISONIC_NORM_N3D ? "N3D"
		: ambisonic.normalization == TEGU_AMBISONIC_NORM_FUMA ? "FuMa" : "unknown";
	std::string text = ordinal(ambisonic.order) + " order ambisonics (" + std::string(ordering) + ", " + std::string(norm) + ")";
	if (ambisonic.extra_stereo)
		text += " + stereo";
	return text;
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

bool is_lfe(tegu_speaker speaker) {
	return speaker == TEGU_SPEAKER_LOW_FREQUENCY || speaker == TEGU_SPEAKER_LOW_FREQUENCY_2;
}

double angle_between(const direction& a, const direction& b) {
	constexpr double to_radians = std::numbers::pi / 180;
	double a_az = a.azimuth_deg * to_radians, a_el = a.elevation_deg * to_radians;
	double b_az = b.azimuth_deg * to_radians, b_el = b.elevation_deg * to_radians;
	double cosine = std::sin(a_el) * std::sin(b_el) + std::cos(a_el) * std::cos(b_el) * std::cos(a_az - b_az);
	return std::acos(std::clamp(cosine, -1.0, 1.0)) / to_radians;
}

std::optional<direction> speaker_direction(tegu_speaker speaker) {
	switch (speaker) {
	case TEGU_SPEAKER_FRONT_LEFT:
	case TEGU_SPEAKER_DOWNMIX_LEFT:           return direction{30.0f, 0.0f};
	case TEGU_SPEAKER_FRONT_RIGHT:
	case TEGU_SPEAKER_DOWNMIX_RIGHT:          return direction{-30.0f, 0.0f};
	case TEGU_SPEAKER_FRONT_CENTER:           return direction{0.0f, 0.0f};
	case TEGU_SPEAKER_FRONT_LEFT_OF_CENTER:   return direction{15.0f, 0.0f};
	case TEGU_SPEAKER_FRONT_RIGHT_OF_CENTER:  return direction{-15.0f, 0.0f};
	case TEGU_SPEAKER_WIDE_LEFT:              return direction{60.0f, 0.0f};
	case TEGU_SPEAKER_WIDE_RIGHT:             return direction{-60.0f, 0.0f};
	case TEGU_SPEAKER_SIDE_LEFT:
	case TEGU_SPEAKER_SIDE_SURROUND_LEFT:
	case TEGU_SPEAKER_SURROUND_DIRECT_LEFT:   return direction{90.0f, 0.0f};
	case TEGU_SPEAKER_SIDE_RIGHT:
	case TEGU_SPEAKER_SIDE_SURROUND_RIGHT:
	case TEGU_SPEAKER_SURROUND_DIRECT_RIGHT:  return direction{-90.0f, 0.0f};
	case TEGU_SPEAKER_BACK_LEFT:              return direction{135.0f, 0.0f};
	case TEGU_SPEAKER_BACK_RIGHT:             return direction{-135.0f, 0.0f};
	case TEGU_SPEAKER_BACK_CENTER:            return direction{180.0f, 0.0f};
	case TEGU_SPEAKER_TOP_CENTER:             return direction{0.0f, 90.0f};
	case TEGU_SPEAKER_TOP_FRONT_LEFT:         return direction{45.0f, 35.0f};
	case TEGU_SPEAKER_TOP_FRONT_CENTER:       return direction{0.0f, 35.0f};
	case TEGU_SPEAKER_TOP_FRONT_RIGHT:        return direction{-45.0f, 35.0f};
	case TEGU_SPEAKER_TOP_SIDE_LEFT:
	case TEGU_SPEAKER_TOP_SURROUND_LEFT:      return direction{90.0f, 45.0f};
	case TEGU_SPEAKER_TOP_SIDE_RIGHT:
	case TEGU_SPEAKER_TOP_SURROUND_RIGHT:     return direction{-90.0f, 45.0f};
	case TEGU_SPEAKER_TOP_BACK_LEFT:          return direction{135.0f, 35.0f};
	case TEGU_SPEAKER_TOP_BACK_CENTER:        return direction{180.0f, 35.0f};
	case TEGU_SPEAKER_TOP_BACK_RIGHT:         return direction{-135.0f, 35.0f};
	case TEGU_SPEAKER_BOTTOM_FRONT_CENTER:    return direction{0.0f, -30.0f};
	case TEGU_SPEAKER_BOTTOM_FRONT_LEFT:      return direction{30.0f, -30.0f};
	case TEGU_SPEAKER_BOTTOM_FRONT_RIGHT:     return direction{-30.0f, -30.0f};
	case TEGU_SPEAKER_LOW_FREQUENCY:
	case TEGU_SPEAKER_LOW_FREQUENCY_2:
	case TEGU_SPEAKER_BINAURAL_LEFT:
	case TEGU_SPEAKER_BINAURAL_RIGHT:
	case TEGU_SPEAKER_UNKNOWN:
		return std::nullopt;
	}
	return std::nullopt;
}

bool is_binaural_layout(std::span<const tegu_speaker> speakers) {
	for (tegu_speaker speaker : speakers) {
		if (speaker == TEGU_SPEAKER_BINAURAL_LEFT || speaker == TEGU_SPEAKER_BINAURAL_RIGHT)
			return true;
	}
	return false;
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
	if (chosen.size() > reported.size())
		return speaker_layout(reported.begin(), reported.end());

	// Speakers the device has keep their channels
	speaker_layout mapped(reported.size(), TEGU_SPEAKER_UNKNOWN);
	std::vector<bool> taken(reported.size(), false);
	std::vector<tegu_speaker> left_over;
	for (tegu_speaker s : chosen) {
		auto it = std::ranges::find(reported, s);
		if (it == reported.end()) {
			left_over.push_back(s);
			continue;
		}
		size_t c = size_t(it - reported.begin());
		mapped[c] = s;
		taken[c] = true;
	}

	// The others go to the free channel whose speaker is nearest in direction. Failing that, they go
	// to the first free channel of unknown position, and are left out when there is none.
	for (tegu_speaker s : left_over) {
		std::optional<direction> dir = speaker_direction(s);
		size_t best = reported.size();
		double best_angle = 0;
		for (size_t c = 0; c < reported.size() && dir; c++) {
			std::optional<direction> there = speaker_direction(reported[c]);
			if (taken[c] || !there)
				continue;
			double angle = angle_between(*dir, *there);
			if (best == reported.size() || angle < best_angle) {
				best = c;
				best_angle = angle;
			}
		}
		if (best == reported.size()) {
			for (size_t c = 0; c < reported.size() && best == reported.size(); c++) {
				if (!taken[c] && !has_position(reported[c]))
					best = c;
			}
		}
		if (best == reported.size())
			continue;
		mapped[best] = s;
		taken[best] = true;
	}
	return mapped;
}

}
