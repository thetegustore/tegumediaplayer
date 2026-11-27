#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality aiff_qualities[] = {
	{msg::bit_depth, 16},
	{msg::bit_depth, 24},
	{msg::bit_depth, 32},
};

inline constexpr export_format aiff = {
	{"aiff", "AIFF", "aiff", aiff_qualities, 0, {}, 8, true, false},
	"aiff",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.bits = quality.value;
		// Without an ID3 chunk the container holds only a few of the tags
		setup.muxer_options.emplace_back("write_id3v2", "1");
		setup.encoder = quality.value == 16 ? "pcm_s16be" : quality.value == 24 ? "pcm_s24be" : "pcm_f32be";
		return setup;
	},
};

}
