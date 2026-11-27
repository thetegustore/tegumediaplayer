#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality flac_qualities[] = {
	{msg::bit_depth, 16},
	{msg::bit_depth, 24},
};

inline constexpr export_format flac = {
	{"flac", "FLAC", "flac", flac_qualities, 0, {}, 8, true, true},
	"flac",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "flac";
		setup.bits = quality.value;
		return setup;
	},
};

}
