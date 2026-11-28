#pragma once

#include "audio/channel_mix.hpp"
#include "audio/crossfeed.hpp"
#include "audio/resampler.hpp"

#include <string>

namespace tegu {

// How the player turns a file's audio into the device's: the resampler that changes its rate and
// speed, the speaker layout, channel mixing, upmixing, crossover, balance, mono, and headphone
// processing
struct audio_conversion {
	resampler_kind resampler = resampler_kind::sinc;
	int zero_crossings = resampler::default_zero_crossings;
	bool keep_pitch = true; // the audio stretches in time at speeds other than 1, keeping its pitch
	downmix_levels levels;
	std::string speaker_layout; // empty for what Windows reports, or a layout name from tegu/layouts.h
	bool prevent_clipping = false;
	upmix_mode upmix = upmix_mode::off;
	int subwoofer_crossover = 0; // Hz, or 0 for off
	int balance = 0; // -100 (left) to 100 (right)
	bool mono = false;
	bool headphone_virtualization = false;
	std::wstring hrtf_path; // empty for the bundled default HRTF set, or path to a SOFA file
	crossfeed_level crossfeed = crossfeed_level::off;

	mix_options mix() const { return {levels, prevent_clipping, upmix, balance, mono}; }

	bool operator==(const audio_conversion&) const = default;
};

}
