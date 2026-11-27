#pragma once

#include "audio/channel_mix.hpp"
#include "audio/resampler.hpp"

#include <string>

namespace tegu {

// How the player turns a file's audio into the device's: the resampler that changes its rate and
// speed, the speaker layout, channel mixing, upmixing, crossover, balance and mono
struct audio_conversion {
	resampler_kind resampler = resampler_kind::sinc;
	int zero_crossings = resampler::default_zero_crossings;
	downmix_levels levels;
	std::string speaker_layout; // empty for what Windows reports, or a layout name from tegu/layouts.h
	bool prevent_clipping = false;
	upmix_mode upmix = upmix_mode::off;
	int subwoofer_crossover = 0; // Hz, or 0 for off
	int balance = 0; // -100 (left) to 100 (right)
	bool mono = false;

	mix_options mix() const { return {levels, prevent_clipping, upmix, balance, mono}; }

	bool operator==(const audio_conversion&) const = default;
};

}
