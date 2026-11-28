#pragma once

#include <optional>
#include <string_view>

namespace tegu {

// Which of a file's ReplayGain values the volume follows
enum class replay_gain_mode {
	off,
	track, // the gain of each track, so every track plays equally loud
	album, // the gain of the track's album, so an album keeps its own differences
};

// How ReplayGain sets the volume
struct replay_gain_options {
	replay_gain_mode mode = replay_gain_mode::off;
	double preamp = 0;          // dB added to the gain of a file with tags
	double untagged_gain = 0;   // dB for a file without tags
	bool prevent_clipping = true; // keeps the tagged peak at or below full scale

	bool operator==(const replay_gain_options&) const = default;
};

// A file's loudness tags. The gains are in dB toward ReplayGain 2.0's reference loudness of -18 LUFS,
// and the peaks are sample values, where 1 is full scale.
struct replay_gain_tags {
	std::optional<double> track_gain;
	std::optional<double> track_peak;
	std::optional<double> album_gain;
	std::optional<double> album_peak;

	bool operator==(const replay_gain_tags&) const = default;
};

// Takes the tag into the loudness tags when it is one: REPLAYGAIN_TRACK_GAIN and its album, track
// peak and album peak kin, and Opus's R128_TRACK_GAIN and R128_ALBUM_GAIN, whatever their case. A
// value that isn't a number leaves the tags as they were.
void read_replay_gain_tag(replay_gain_tags& tags, std::wstring_view key, std::wstring_view value);

// The factor the samples are scaled by. The chosen mode's gain stands in for the other's when the file
// lacks it.
double replay_gain_factor(const replay_gain_tags& tags, const replay_gain_options& options);

}
