#pragma once

#include "video/h273.hpp"
#include "video/video_format.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

namespace tegu {

// What a frame's pixels stand for
struct video_color {
	h273::primaries primaries = h273::primaries::unspecified;
	h273::transfer transfer = h273::transfer::unspecified;
	h273::matrix matrix = h273::matrix::unspecified;
	bool full_range = false; // for YUV
	h273::chroma_location chroma_location = h273::chroma_location::unspecified;
	double max_content_light = 0;     // nits of the brightest pixel the content declares, or 0
	double mastering_luminance = 0;   // nits the content was mastered for at most, or 0
};

// A decoded video frame: its pixels in memory, or a texture on the GPU that stays locked for the
// frame while any copy of the frame holds it
struct video_frame {
	video_format format;
	int width = 0;
	int height = 0;
	double pixel_aspect = 1; // the width of a pixel over its height
	video_color color;

	// In memory, plane p starts at offsets[p] in pixels, with strides[p] bytes from row to row
	std::vector<uint8_t> pixels;
	std::array<uint32_t, 3> offsets = {};
	std::array<uint32_t, 3> strides = {};

	// On the GPU, a texture of the device that shows video, of at least the frame's size
	Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
	std::shared_ptr<const void> texture_lock;

	bool empty() const { return width <= 0 || height <= 0 || (format.gpu ? !texture : pixels.empty()); }

	// Lets go of the frame's texture, and of its pixels while keeping their memory for the next frame
	void clear() {
		width = height = 0;
		pixels.clear();
		texture.Reset();
		texture_lock.reset();
	}
};

}
