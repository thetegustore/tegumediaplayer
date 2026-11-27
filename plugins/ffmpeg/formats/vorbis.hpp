#pragma once

#include "ffmpeg/formats/format.hpp"

namespace tegu::ffmpeg_plugin::formats {

inline constexpr encoder_quality vorbis_qualities[] = {
	{msg::quality, 10},
	{msg::quality, 8},
	{msg::quality, 6},
	{msg::quality, 5},
	{msg::quality, 4},
	{msg::quality, 2},
	{msg::quality, 0},
};

// Ogg files keep their tags in the audio stream, and FFmpeg's Ogg muxer takes no cover art
inline constexpr export_format vorbis = {
	{"vorbis", "Ogg Vorbis", "ogg", vorbis_qualities, 3, {}, 8, true, false},
	"ogg",
	[](const encoder_quality& quality) {
		encoder_setup setup;
		setup.encoder = "libvorbis";
		setup.quality = quality.value;
		return setup;
	},
};

}
