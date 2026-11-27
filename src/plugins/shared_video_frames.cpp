#include "plugins/shared_video_frames.hpp"

#include "plugins/plugin_protocol.hpp"

#include <string>

namespace tegu {

namespace {

// Whether the renderer reads textures of the format as they are
bool readable(DXGI_FORMAT format) {
	switch (format) {
	case DXGI_FORMAT_B8G8R8A8_UNORM:
	case DXGI_FORMAT_R10G10B10A2_UNORM:
	case DXGI_FORMAT_NV12:
	case DXGI_FORMAT_P010:
		return true;
	default:
		return false;
	}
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
		D3D11_TEXTURE2D_DESC desc;
		texture->texture()->GetDesc(&desc);
		if (!readable(desc.Format))
			return nullptr;
		frames->m_textures.push_back(std::move(texture));
	}
	return frames;
}

bool shared_video_frames::take(uint32_t texture, int width, int height, video_frame& frame) {
	if (texture >= m_textures.size())
		return false;
	std::shared_ptr<shared_texture> source = m_textures[texture];
	if (!source->lock(texture_wait_ms))
		return false;
	frame.texture_lock = std::shared_ptr<const void>(source.get(), [source](const void*) { source->unlock(); });
	frame.texture = source->texture();
	frame.width = width;
	frame.height = height;
	return true;
}

}
