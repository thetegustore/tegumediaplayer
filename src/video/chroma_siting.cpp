#include "video/chroma_siting.hpp"

namespace tegu {

chroma_transform chroma_siting(h273::chroma_location location, int log2_subsample_x, int log2_subsample_y, std::array<unsigned, 2> luma_size, std::array<unsigned, 2> chroma_size) {
	if (location == h273::chroma_location::unspecified)
		location = h273::chroma_location::left;
	int position[2] = {}; // of the first chroma sample from the first luma sample, in 1/256 luma samples
	h273::chroma_position(location, position[0], position[1]);

	// Chroma sample i sits at luma sample i * step + d. Luma texel j covers coordinates around
	// (j + 0.5) / luma size, and chroma texel i around (i + 0.5) / chroma size.
	chroma_transform t;
	int log2_subsample[2] = {log2_subsample_x, log2_subsample_y};
	for (int axis = 0; axis < 2; axis++) {
		double step = double(1 << log2_subsample[axis]);
		double d = log2_subsample[axis] > 0 ? position[axis] / 256.0 : 0.0;
		double luma = luma_size[axis];
		double chroma = chroma_size[axis];
		t.scale[axis] = float(luma / (step * chroma));
		t.offset[axis] = float((0.5 - (0.5 + d) / step) / chroma);
	}
	return t;
}

}
