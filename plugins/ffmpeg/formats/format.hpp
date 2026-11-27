#pragma once

#include <tegu/plugin.h>

#include <string>
#include <utility>
#include <vector>

namespace tegu::ffmpeg_plugin {

// How to set up FFmpeg's encoder for a quality of a format
struct encoder_setup {
	std::string encoder; // FFmpeg's name for it
	int bits = 0;        // of each sample of an encoder for samples of a depth, 32 for floating point
	int bit_rate = 0;    // in bits per second, 0 for the encoder's own
	int quality = -1;    // for the encoder's quality scale, -1 for none
	std::vector<std::pair<std::string, std::string>> options;       // the encoder's own
	std::vector<std::pair<std::string, std::string>> muxer_options; // the container's own
};

// A format the plugin exports to: what the role declares of it, FFmpeg's name for its container, and
// the encoder's setup for each quality
struct export_format {
	encoder_format info;
	const char* muxer;
	encoder_setup (*setup)(const encoder_quality& quality);
};

}
