#include "video/video_format.hpp"

namespace tegu {

bool video_format::valid() const {
	switch (layout) {
	case TEGU_LAYOUT_BGRA:
	case TEGU_LAYOUT_X2BGR10:
		return true;
	case TEGU_LAYOUT_PLANAR:
	case TEGU_LAYOUT_SEMIPLANAR:
		break;
	default:
		return false;
	}

	if (gpu) {
		// The textures DXGI has: NV12 and P010
		bool subsampled = chroma_shift_x == 1 && chroma_shift_y == 1;
		return layout == TEGU_LAYOUT_SEMIPLANAR && subsampled && ((depth == 8 && shift == 0) || (depth == 10 && shift == 6));
	}
	return depth >= 8 && depth <= 16 && shift >= 0 && depth + shift <= 16 && chroma_shift_x >= 0 && chroma_shift_x <= 2 && chroma_shift_y >= 0 && chroma_shift_y <= 2;
}

video_format video_format_of_pixel_format(uint32_t pixel_format) {
	video_format f;
	switch (pixel_format) {
	case TEGU_PIXELS_BGRA:
		f.layout = TEGU_LAYOUT_BGRA;
		break;
	case TEGU_PIXELS_I420:
		f.layout = TEGU_LAYOUT_PLANAR;
		f.chroma_shift_x = f.chroma_shift_y = 1;
		break;
	case TEGU_PIXELS_GPU_BGRA:
		f.layout = TEGU_LAYOUT_BGRA;
		f.gpu = true;
		break;
	case TEGU_PIXELS_GPU_RGB10:
		f.layout = TEGU_LAYOUT_X2BGR10;
		f.gpu = true;
		break;
	default:
		break;
	}
	return f;
}

std::string video_format_name(const video_format& format) {
	if (format.layout == TEGU_LAYOUT_BGRA)
		return "bgra";
	if (format.layout == TEGU_LAYOUT_X2BGR10)
		return "x2bgr10le";

	// The chroma subsampling as J:a:b names it, by the horizontal and the vertical shift
	static constexpr const char* ratios[3][3] = {{"444", "440", "440"}, {"422", "420", "420"}, {"411", "410", "410"}};
	std::string ratio = ratios[format.chroma_shift_x][format.chroma_shift_y];
	std::string depth = std::to_string(format.depth);

	if (format.layout == TEGU_LAYOUT_PLANAR) {
		std::string name = "yuv" + ratio + "p";
		if (format.depth > 8)
			name += depth + (format.shift > 0 ? "msb" : "") + "le";
		return name;
	}

	// Semi-planar: NV12 and the like at 8 bits, and P010 and the like above
	if (format.depth == 8)
		return ratio == "420" ? "nv12" : ratio == "422" ? "nv16" : "nv24";
	return std::string("p") + (ratio == "420" ? "0" : ratio == "422" ? "2" : "4") + depth + "le";
}

}
