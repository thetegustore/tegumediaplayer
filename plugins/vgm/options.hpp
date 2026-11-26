#pragma once

namespace tegu::vgm {

// How the plugin plays songs. The player fills the struct in from its options window.
struct options {
	// The index into output_rates of the rate songs are rendered at. A song keeps the rate it opened
	// with while it plays.
	int rate = 0;
};

inline constexpr int output_rates[] = {48000, 44100, 96000, 32000, 22050};

}
