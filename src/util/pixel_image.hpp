#pragma once

#include <cstdint>
#include <vector>

namespace tegu {

// A picture in 32-bit BGRA with straight alpha, top row first. Empty when it has no pixels.
struct pixel_image {
	std::vector<uint32_t> pixels;
	int width = 0;
	int height = 0;

	bool empty() const { return pixels.empty(); }
};

}
