#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality aac_qualities[] = {
	{msg::bit_rate, 320},
	{msg::bit_rate, 256},
	{msg::bit_rate, 192},
	{msg::bit_rate, 160},
	{msg::bit_rate, 128},
	{msg::bit_rate, 96},
	{msg::bit_rate, 64},
};

// The rates FFmpeg's AAC encoder takes
inline constexpr int aac_sample_rates[] = {7350, 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 64000, 88200, 96000};

// AAC in an MP4 container, which the iPod muxer writes with the .m4a name
inline constexpr export_format aac = {
	{"aac", "AAC (M4A)", "m4a", aac_qualities, 2, aac_sample_rates, 8, true, true},
	"ipod",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "aac";
		setup.bit_rate = quality.value * 1000;
		return setup;
	},
};

}
