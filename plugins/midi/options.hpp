#pragma once

#include "midi/msgs/msgs.h"

namespace tegu::midi {

// How the plugin plays songs. The player fills the struct in from its options window.
struct options {
	// The UTF-8 path of the DLS file to play songs with, or empty for the General MIDI sound set of
	// Windows
	const char* sound_set = "";

	// Messages reach the synth at their exact time, instead of at the start of the next 10 ms pass of
	// the audio engine
	bool exact_timing = false;

	// The rest let sound sets play that the synth of Windows can't play in full.

	// Instruments without an articulation play with the default one, instead of the whole sound
	// set failing to load
	bool default_articulation = false;

	// Drum parts whose kit the sound set lacks play one of its kits from another bank, instead of
	// nothing
	bool any_drum_kit = false;
};

inline MsgsCompatibility synth_compatibility(const options& o) {
	return {o.default_articulation, o.any_drum_kit};
}

}
