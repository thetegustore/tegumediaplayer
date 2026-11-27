#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality opus_qualities[] = {
	{msg::bit_rate, 256},
	{msg::bit_rate, 192},
	{msg::bit_rate, 160},
	{msg::bit_rate, 128},
	{msg::bit_rate, 96},
	{msg::bit_rate, 64},
	{msg::bit_rate, 48},
	{msg::bit_rate, 32},
};

// The rates libopus takes
inline constexpr int opus_sample_rates[] = {8000, 12000, 16000, 24000, 48000};

inline constexpr export_format opus = {
	{"opus", "Opus", "opus", opus_qualities, 3, opus_sample_rates, 8, true, false},
	"opus",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "libopus";
		setup.bit_rate = quality.value * 1000;
		return setup;
	},
};

}
