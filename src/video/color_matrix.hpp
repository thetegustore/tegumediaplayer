#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <array>

namespace tegu {

// How YCbCr samples arrive in the shader. Each is a code value of depth bits, shifted left by shift
// bits inside a container_bits-wide UNORM texel.
struct yuv_sampling {
	int depth = 8;
	int container_bits = 8;
	int shift = 0;
};

// Row-major 3x4 matrix that turns sampled (Y, Cb, Cr, 1) into R'G'B'. A stream that doesn't name
// its color space gets BT.709 at HD sizes and BT.601 below, and one that doesn't name its range
// gets limited range.
std::array<float, 12> yuv_to_rgb_matrix(AVColorSpace space, AVColorRange range, int width, int height, const yuv_sampling& sampling);

}
