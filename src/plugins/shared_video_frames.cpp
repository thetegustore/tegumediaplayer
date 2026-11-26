#include "plugins/shared_video_frames.hpp"

#include "player/session.hpp"
#include "plugins/plugin_protocol.hpp"

#include <string>

namespace tegu {

namespace {

// The frames that can be out at once: those in the queue, one held back during an exact seek, and
// the one being copied
constexpr int pool_frames = video_queue_frames + 2;

AVPixelFormat frame_format(uint32_t pixel_format) {
	switch (pixel_format) {
	case TEGU_PIXELS_GPU_BGRA:
		return AV_PIX_FMT_BGRA;
	case TEGU_PIXELS_GPU_RGB10:
		return AV_PIX_FMT_X2BGR10;
	default:
		return AV_PIX_FMT_NONE;
	}
}

}

std::unique_ptr<shared_video_frames> shared_video_frames::open(ID3D11Device* device, DWORD process_id, uint32_t file_number, uint32_t texture_count, int width, int height, uint32_t pixel_format) {
	AVPixelFormat format = frame_format(pixel_format);
	if (!device || format == AV_PIX_FMT_NONE)
		return nullptr;

	std::unique_ptr<shared_video_frames> frames(new shared_video_frames);
	for (uint32_t i = 0; i < texture_count; i++) {
		auto texture = shared_texture::open(device, shared_name(process_id, file_number, L"frame" + std::to_wstring(i)));
		if (!texture)
			return nullptr;
		frames->m_textures.push_back(std::move(texture));
	}

	// A pool of frames in one array texture, which the renderer reads like a decoder's surfaces
	av::buffer_ref_ptr device_context = av::d3d11_device_context(device);
	if (!device_context)
		return nullptr;
	frames->m_frames.reset(av_hwframe_ctx_alloc(device_context.get()));
	if (!frames->m_frames)
		return nullptr;
	auto* ctx = reinterpret_cast<AVHWFramesContext*>(frames->m_frames->data);
	ctx->format = AV_PIX_FMT_D3D11;
	ctx->sw_format = format;
	ctx->width = width;
	ctx->height = height;
	ctx->initial_pool_size = pool_frames;
	static_cast<AVD3D11VAFramesContext*>(ctx->hwctx)->BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (av_hwframe_ctx_init(frames->m_frames.get()) < 0)
		return nullptr;
	return frames;
}

bool shared_video_frames::copy(uint32_t texture, AVFrame* frame) {
	if (texture >= m_textures.size() || av_hwframe_get_buffer(m_frames.get(), frame, 0) < 0)
		return false;
	shared_texture& source = *m_textures[texture];
	if (!source.lock(texture_wait_ms)) {
		av_frame_unref(frame);
		return false;
	}

	auto* ctx = reinterpret_cast<AVHWFramesContext*>(m_frames->data);
	auto* device_ctx = static_cast<AVD3D11VADeviceContext*>(ctx->device_ctx->hwctx);
	auto* target = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
	auto index = UINT(reinterpret_cast<intptr_t>(frame->data[1]));
	device_ctx->lock(device_ctx->lock_ctx);
	device_ctx->device_context->CopySubresourceRegion(target, index, 0, 0, 0, source.texture(), 0, nullptr);
	device_ctx->unlock(device_ctx->lock_ctx);
	source.unlock();
	return true;
}

AVPixelFormat shared_video_frames::pixel_format() const {
	return reinterpret_cast<const AVHWFramesContext*>(m_frames->data)->sw_format;
}

}
