#pragma once

#include "video/h273.hpp"

#include <array>

namespace tegu {

// Where to read a frame's chroma texture for a point of its luma texture: at the luma texture
// coordinates times scale, plus offset.
struct chroma_transform {
	std::array<float, 2> scale = {1, 1};
	std::array<float, 2> offset = {0, 0};

	bool operator==(const chroma_transform&) const = default;
};

// For textures of the given sizes in texels, which may extend past the frame. The chroma texture
// is subsampled by the given shifts. Subsampled chroma without a location sits left of center, as
// MPEG-2, H.264 and HEVC place it by default.
chroma_transform chroma_siting(h273::chroma_location location, int log2_subsample_x, int log2_subsample_y, std::array<unsigned, 2> luma_size, std::array<unsigned, 2> chroma_size);

}
