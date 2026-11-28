#include "player/replay_gain.hpp"

#include "util/number_text.hpp"
#include "util/text_compare.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

namespace {

// Opus's R128 gains count from EBU R128's -23 LUFS, 5 dB below ReplayGain 2.0's reference
constexpr double r128_to_replay_gain = 5;

// A gain as files write it, such as "-6.52 dB" or "+1.2 dB", or a peak, such as "0.988"
std::optional<double> tag_number(std::wstring_view value) {
	while (!value.empty() && value.back() == L' ')
		value.remove_suffix(1);
	if (value.size() >= 2 && equal_ignoring_case(value.substr(value.size() - 2), L"dB"))
		value.remove_suffix(2);
	while (!value.empty() && value.front() == L' ')
		value.remove_prefix(1);
	if (!value.empty() && value.front() == L'+')
		value.remove_prefix(1);
	return parse_editable_number(value);
}

}

void read_replay_gain_tag(replay_gain_tags& tags, std::wstring_view key, std::wstring_view value) {
	std::optional<double> number = tag_number(value);
	if (!number)
		return;
	if (equal_ignoring_case(key, L"REPLAYGAIN_TRACK_GAIN"))
		tags.track_gain = *number;
	else if (equal_ignoring_case(key, L"REPLAYGAIN_TRACK_PEAK"))
		tags.track_peak = *number;
	else if (equal_ignoring_case(key, L"REPLAYGAIN_ALBUM_GAIN"))
		tags.album_gain = *number;
	else if (equal_ignoring_case(key, L"REPLAYGAIN_ALBUM_PEAK"))
		tags.album_peak = *number;

	// Opus writes its gains in 1/256 dB, as RFC 7845 says
	else if (equal_ignoring_case(key, L"R128_TRACK_GAIN"))
		tags.track_gain = *number / 256 + r128_to_replay_gain;
	else if (equal_ignoring_case(key, L"R128_ALBUM_GAIN"))
		tags.album_gain = *number / 256 + r128_to_replay_gain;
}

double replay_gain_factor(const replay_gain_tags& tags, const replay_gain_options& options) {
	if (options.mode == replay_gain_mode::off)
		return 1;

	bool album = options.mode == replay_gain_mode::album;
	std::optional<double> gain = album ? tags.album_gain : tags.track_gain;
	std::optional<double> peak = album ? tags.album_peak : tags.track_peak;
	if (!gain) {
		gain = album ? tags.track_gain : tags.album_gain;
		peak = album ? tags.track_peak : tags.album_peak;
	}
	if (!gain)
		return std::pow(10.0, options.untagged_gain / 20);

	double factor = std::pow(10.0, (*gain + options.preamp) / 20);
	if (options.prevent_clipping && peak && *peak > 0)
		factor = std::min(factor, 1 / *peak);
	return factor;
}

}
