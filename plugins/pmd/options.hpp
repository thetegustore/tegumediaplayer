#pragma once

namespace tegu::pmd {

// How the plugin plays songs. The player fills the struct in from its options window.
struct options {
	// The UTF-8 path of the folder with the YM2608's drum samples and shared PCM banks, or empty to
	// look beside the song and then in the pmd-samples folder next to the plugin
	const char* samples = "";

	// The index into synthesis_rates of the rate the YM2608 is synthesized at
	int rate = 0;

	// The K part plays the YM2608's rhythm sounds along with its SSG drums, as PMD does
	bool rhythm_with_ssg_drums = true;

	// The K part plays its drums through PPS samples instead of the SSG
	bool pps_drums = false;
};

// The rates the YM2608 is synthesized at. The first is the chip's own rate.
inline constexpr int synthesis_rates[] = {55466, 48000, 44100, 22050, 11025};

}
