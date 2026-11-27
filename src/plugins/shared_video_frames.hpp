#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "plugins/shared_texture.hpp"

#include <memory>
#include <vector>

#include <windows.h>

namespace tegu {

// The shared textures a plugin process draws its frames into, as frames the renderer reads from the
// textures themselves. A frame of AV_PIX_FMT_D3D11 without a hardware frames context points at its
// texture in data[0] and keeps the texture locked until the last reference to the frame ends, so the
// plugin process draws the next frame into another texture meanwhile.
class shared_video_frames {
public:
	// Opens the plugin process's textures for a file on the device. Returns null when they can't be
	// opened.
	static std::unique_ptr<shared_video_frames> open(ID3D11Device* device, DWORD process_id, uint32_t file_number, uint32_t texture_count);

	shared_video_frames(const shared_video_frames&) = delete;
	shared_video_frames& operator=(const shared_video_frames&) = delete;

	// Locks the texture and makes the frame show its first width by height texels. Returns false when
	// the texture can't be had, such as when the plugin process ended while it drew into it.
	bool take(uint32_t texture, int width, int height, AVFrame* frame);

	// The format of the frames' pixels on the GPU
	AVPixelFormat pixel_format() const;

private:
	shared_video_frames() = default;

	std::vector<std::shared_ptr<shared_texture>> m_textures;
};

}
