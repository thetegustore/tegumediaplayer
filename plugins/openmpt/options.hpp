#pragma once

namespace tegu::openmpt {

// How the plugin plays songs. The player fills the struct in from its options window.
struct options {
	// The index into output_rates of the rate songs are rendered at. A song keeps the rate it opened
	// with while it plays.
	int rate = 0;

	// The index into interpolation_lengths of the filter that resamples instruments
	int interpolation = 0;

	// How far apart the channels sit in the stereo field, in percent
	float stereo_separation = 100;

	// Volume changes at a note's start and end ramp instead of jumping
	bool volume_ramping = true;

	// Amiga modules play through the sound characteristics of the Amiga's sound chip
	bool amiga_resampler = false;
};

inline constexpr int output_rates[] = {48000, 44100, 96000, 32000, 22050};

// The filter lengths libopenmpt takes, where 0 leaves the choice to the library
inline constexpr int interpolation_lengths[] = {0, 1, 2, 4, 8};

}
