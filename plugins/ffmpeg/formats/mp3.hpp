#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality mp3_qualities[] = {
	{msg::lame_vbr, 0},
	{msg::lame_vbr, 2},
	{msg::lame_vbr, 4},
	{msg::lame_vbr, 6},
	{msg::bit_rate, 320},
	{msg::bit_rate, 256},
	{msg::bit_rate, 192},
	{msg::bit_rate, 160},
	{msg::bit_rate, 128},
	{msg::bit_rate, 96},
	{msg::bit_rate, 64},
};

// The rates libmp3lame takes
inline constexpr int mp3_sample_rates[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};

inline constexpr export_format mp3 = {
	{"mp3", "MP3", "mp3", mp3_qualities, 1, mp3_sample_rates, 2, true, true},
	"mp3",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "libmp3lame";
		if (quality.kind == msg::lame_vbr)
			setup.quality = quality.value;
		else
			setup.bit_rate = quality.value * 1000;
		return setup;
	},
};

}
