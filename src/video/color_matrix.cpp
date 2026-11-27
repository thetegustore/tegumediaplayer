#include "video/color_matrix.hpp"

namespace tegu {

std::array<float, 12> yuv_to_rgb_matrix(h273::matrix space, bool full_range, int width, int height, const yuv_sampling& sampling) {
	// Luma coefficients of the color space
	double kr, kb;
	switch (space) {
	case h273::matrix::bt709:
		kr = 0.2126, kb = 0.0722;
		break;
	case h273::matrix::bt470bg:
	case h273::matrix::smpte170m:
		kr = 0.299, kb = 0.114;
		break;
	case h273::matrix::fcc:
		kr = 0.30, kb = 0.11;
		break;
	case h273::matrix::smpte240m:
		kr = 0.212, kb = 0.087;
		break;
	case h273::matrix::bt2020_ncl:
	case h273::matrix::bt2020_cl:
		kr = 0.2627, kb = 0.0593;
		break;
	default:
		// The same guess mpv makes for untagged video
		if (width >= 1280 || height > 576)
			kr = 0.2126, kb = 0.0722;
		else
			kr = 0.299, kb = 0.114;
		break;
	}
	double kg = 1 - kr - kb;

	// R'G'B' from Y' in [0, 1] and Pb, Pr in [-0.5, 0.5]
	const double m[3][3] = {
		{1, 0, 2 - 2 * kr},
		{1, -kb * (2 - 2 * kb) / kg, -kr * (2 - 2 * kr) / kg},
		{1, 2 - 2 * kb, 0},
	};

	// Code value from the sampled texel, then the code value's offset and scale
	int d = sampling.depth;
	double code_per_sample = double((1u << sampling.container_bits) - 1) / double(1u << sampling.shift);
	double y_offset, y_range, c_offset, c_range;
	if (full_range) {
		y_offset = 0;
		y_range = double((1u << d) - 1);
		c_offset = double(1u << (d - 1));
		c_range = double((1u << d) - 1);
	} else {
		double unit = double(1u << (d - 8));
		y_offset = 16 * unit;
		y_range = 219 * unit;
		c_offset = 128 * unit;
		c_range = 224 * unit;
	}
	double y_scale = code_per_sample / y_range;
	double y_bias = -y_offset / y_range;
	double c_scale = code_per_sample / c_range;
	double c_bias = -c_offset / c_range;

	std::array<float, 12> out;
	for (int row = 0; row < 3; row++) {
		out[row * 4 + 0] = float(m[row][0] * y_scale);
		out[row * 4 + 1] = float(m[row][1] * c_scale);
		out[row * 4 + 2] = float(m[row][2] * c_scale);
		out[row * 4 + 3] = float(m[row][0] * y_bias + (m[row][1] + m[row][2]) * c_bias);
	}
	return out;
}

}
