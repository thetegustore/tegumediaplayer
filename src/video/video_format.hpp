#pragma once

#include <tegu/abi.h>

#include <cstdint>
#include <string>

namespace tegu {

// The format of a plugin's video frames, as tegu_video_format says it
struct video_format {
	tegu_video_layout layout = TEGU_LAYOUT_NONE;
	bool gpu = false;
	int depth = 8; // bits in the value of each sample of a layout of Y, U and V
	int shift = 0; // how far the value is shifted up within its sample
	int chroma_shift_x = 0; // log2 of how much smaller the chroma planes are than the luma plane
	int chroma_shift_y = 0;

	bool operator==(const video_format&) const = default;

	bool has_chroma() const { return layout == TEGU_LAYOUT_PLANAR || layout == TEGU_LAYOUT_SEMIPLANAR; }

	// Whether the player reads the format
	bool valid() const;

	// Bytes in each sample of a layout of Y, U and V
	int sample_bytes() const { return depth + shift > 8 ? 2 : 1; }

	// The width or height of a chroma plane, in samples
	uint32_t chroma_width(uint32_t luma_width) const { return (luma_width + (1u << chroma_shift_x) - 1) >> chroma_shift_x; }
	uint32_t chroma_height(uint32_t luma_height) const { return (luma_height + (1u << chroma_shift_y) - 1) >> chroma_shift_y; }
};

// The format a tegu_pixel_format names, or a format with no layout for a value that isn't one
video_format video_format_of_pixel_format(uint32_t pixel_format);

// The format's name as FFmpeg names its pixel formats, such as "yuv420p10le" or "nv12", for a valid
// format
std::string video_format_name(const video_format& format);

}
