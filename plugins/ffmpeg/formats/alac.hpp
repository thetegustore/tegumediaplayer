#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality alac_qualities[] = {
	{msg::bit_depth, 16},
	{msg::bit_depth, 24},
};

// Apple Lossless in an MP4 container, which the iPod muxer writes with the .m4a name
inline constexpr export_format alac = {
	{"alac", "Apple Lossless (M4A)", "m4a", alac_qualities, 0, {}, 8, true, true},
	"ipod",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "alac";
		setup.bits = quality.value;
		return setup;
	},
};

}
