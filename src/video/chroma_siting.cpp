#include "video/chroma_siting.hpp"

namespace tegu {

chroma_transform chroma_siting(AVChromaLocation location, int log2_subsample_x, int log2_subsample_y, std::array<unsigned, 2> luma_size, std::array<unsigned, 2> chroma_size) {
	if (location == AVCHROMA_LOC_UNSPECIFIED)
		location = AVCHROMA_LOC_LEFT;
	int position[2] = {}; // of the first chroma sample from the first luma sample, in 1/256 luma samples
	if (av_chroma_location_enum_to_pos(&position[0], &position[1], location) < 0)
		position[0] = position[1] = 128;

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
