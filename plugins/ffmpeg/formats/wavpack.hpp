#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality wavpack_qualities[] = {
	{msg::bit_depth, 16},
	{msg::bit_depth, 24},
	{msg::bit_depth, 32},
};

// FFmpeg's muxer for WavPack writes no tags
inline constexpr export_format wavpack = {
	{"wavpack", "WavPack", "wv", wavpack_qualities, 0, {}, 8, false, false},
	"wv",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "wavpack";
		setup.bits = quality.value;
		return setup;
	},
};

}
