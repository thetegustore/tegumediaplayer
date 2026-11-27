#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality wav_qualities[] = {
	{msg::bit_depth, 16},
	{msg::bit_depth, 24},
	{msg::bit_depth, 32},
};

inline constexpr export_format wav = {
	{"wav", "WAV", "wav", wav_qualities, 0, {}, 8, true, false},
	"wav",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.bits = quality.value;
		setup.encoder = quality.value == 16 ? "pcm_s16le" : quality.value == 24 ? "pcm_s24le" : "pcm_f32le";
		return setup;
	},
};

}
