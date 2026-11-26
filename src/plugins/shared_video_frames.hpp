#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "plugins/shared_texture.hpp"

#include <memory>
#include <vector>

#include <windows.h>

namespace tegu {

// The frames a plugin process draws into shared textures, as GPU frames on the player's device. Each
// frame is a copy, so the plugin process can draw the next frame into the texture at once.
class shared_video_frames {
public:
	// Opens the plugin process's textures for a file on the device. Returns null when they can't be
	// opened or the device can't hold frames in their format.
	static std::unique_ptr<shared_video_frames> open(ID3D11Device* device, DWORD process_id, uint32_t file_number, uint32_t texture_count, int width, int height, uint32_t pixel_format);

	shared_video_frames(const shared_video_frames&) = delete;
	shared_video_frames& operator=(const shared_video_frames&) = delete;

	// Copies the frame in the texture into a new frame. Returns false when the texture can't be had,
	// such as when the plugin process ended while it drew into it.
	bool copy(uint32_t texture, AVFrame* frame);

	// The format of the frames' pixels on the GPU
	AVPixelFormat pixel_format() const;

private:
	shared_video_frames() = default;

	std::vector<std::unique_ptr<shared_texture>> m_textures;
	av::buffer_ref_ptr m_frames; // an AVHWFramesContext on the device
};

}
