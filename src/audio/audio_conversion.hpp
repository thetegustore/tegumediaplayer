#pragma once

#include "audio/channel_mix.hpp"
#include "audio/resampler.hpp"

namespace tegu {

// How the player turns a file's audio into the device's: the resampler that changes its rate and
// speed, and the levels of the channels a downmix moves
struct audio_conversion {
	resampler_kind resampler = resampler_kind::sinc;
	int zero_crossings = resampler::default_zero_crossings;
	downmix_levels levels;

	bool operator==(const audio_conversion&) const = default;
};

}
