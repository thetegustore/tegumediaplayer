#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "plugins/plugin_protocol.hpp"
#include "plugins/video_format.hpp"

#include <cstdint>
#include <optional>

namespace tegu {

// How the frames of a plugin's format in memory become FFmpeg frames, which the renderer reads
struct frame_conversion {
	AVPixelFormat format = AV_PIX_FMT_NONE;

	// The samples of Y, U and V as they sit in the frames made. The plugin's samples copy as they
	// are when these are the plugin's own depth and shift, and otherwise each one is moved down by
	// its shift, then up to the depth.
	int depth = 8;
	int shift = 0;
	bool copies = true;
};

// The conversion into a format FFmpeg has, with the plugin's depth or else the next one up. Returns
// nothing for a format with none.
std::optional<frame_conversion> plan_frame_conversion(const video_format& format);

// Writes the frame's planes from the slot's, which hold pixels as layout says. The frame has its
// buffers.
void copy_frame_pixels(const video_format& format, const frame_conversion& conversion, const video_layout& layout, const uint8_t* pixels, AVFrame* frame);

}
