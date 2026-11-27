#include "plugins/shared_video_frames.hpp"

#include "plugins/plugin_protocol.hpp"

#include <string>

namespace tegu {

namespace {

// What a frame holds on to for its texture
struct held_texture {
	std::shared_ptr<shared_texture> texture;
};

void release_texture(void*, uint8_t* data) {
	auto* held = reinterpret_cast<held_texture*>(data);
	held->texture->unlock();
	delete held;
}

}

std::unique_ptr<shared_video_frames> shared_video_frames::open(ID3D11Device* device, DWORD process_id, uint32_t file_number, uint32_t texture_count) {
	if (!device || texture_count == 0)
		return nullptr;
	std::unique_ptr<shared_video_frames> frames(new shared_video_frames);
	for (uint32_t i = 0; i < texture_count; i++) {
		std::unique_ptr<shared_texture> texture = shared_texture::open(device, shared_name(process_id, file_number, L"frame" + std::to_wstring(i)));
		if (!texture)
			return nullptr;
		frames->m_textures.push_back(std::move(texture));
	}

	// Frames in the formats the renderer reads
	return frames->pixel_format() == AV_PIX_FMT_NONE ? nullptr : std::move(frames);
}

bool shared_video_frames::take(uint32_t texture, int width, int height, AVFrame* frame) {
	if (texture >= m_textures.size())
		return false;
	std::shared_ptr<shared_texture>& source = m_textures[texture];
	if (!source->lock(texture_wait_ms))
		return false;
	auto* held = new held_texture{source};
	frame->buf[0] = av_buffer_create(reinterpret_cast<uint8_t*>(held), sizeof(*held), release_texture, nullptr, 0);
	if (!frame->buf[0]) {
		source->unlock();
		delete held;
		return false;
	}
	frame->format = AV_PIX_FMT_D3D11;
	frame->width = width;
	frame->height = height;
	frame->data[0] = reinterpret_cast<uint8_t*>(source->texture());
	return true;
}

AVPixelFormat shared_video_frames::pixel_format() const {
	if (m_textures.empty())
		return AV_PIX_FMT_NONE;
	D3D11_TEXTURE2D_DESC desc;
	m_textures[0]->texture()->GetDesc(&desc);
	switch (desc.Format) {
	case DXGI_FORMAT_B8G8R8A8_UNORM:
		return AV_PIX_FMT_BGRA;
	case DXGI_FORMAT_R10G10B10A2_UNORM:
		return AV_PIX_FMT_X2BGR10;
	case DXGI_FORMAT_NV12:
		return AV_PIX_FMT_NV12;
	case DXGI_FORMAT_P010:
		return AV_PIX_FMT_P010;
	default:
		return AV_PIX_FMT_NONE;
	}
}

}
