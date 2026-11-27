#include "ffmpeg/video_output.hpp"

#include <tegu/plugin.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <cstring>

namespace tegu::ffmpeg_plugin {

namespace {

namespace vf = tegu::video_formats;

// The format of tegu_video_format that is the same as FFmpeg's, if there is one
std::optional<tegu_video_format> same_format(AVPixelFormat format) {
	switch (format) {
	case AV_PIX_FMT_NV12:
		return vf::nv12;
	case AV_PIX_FMT_P010LE:
		return vf::p010;
	case AV_PIX_FMT_P012LE:
		return vf::p012;
	case AV_PIX_FMT_P016LE:
		return vf::p016;
	case AV_PIX_FMT_BGRA:
	case AV_PIX_FMT_BGR0:
		return vf::bgra;
	case AV_PIX_FMT_X2BGR10LE:
		return vf::x2bgr10;
	default:
		break;
	}

	// Planar Y, U and V of one depth, each sample alone in its byte or two
	const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(format);
	constexpr uint64_t unplanar = AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_FLOAT | AV_PIX_FMT_FLAG_ALPHA | AV_PIX_FMT_FLAG_BAYER;
	if (!d || !(d->flags & AV_PIX_FMT_FLAG_PLANAR) || (d->flags & unplanar) || d->nb_components != 3)
		return std::nullopt;
	int depth = d->comp[0].depth;
	if (depth < 8 || depth > 16)
		return std::nullopt;
	for (int i = 0; i < 3; i++) {
		const AVComponentDescriptor& c = d->comp[i];
		if (c.plane != i || c.depth != depth || c.shift != d->comp[0].shift || c.offset != 0 || c.step != (depth > 8 ? 2 : 1))
			return std::nullopt;
	}
	return vf::planar(uint32_t(depth), d->log2_chroma_w, d->log2_chroma_h, uint32_t(d->comp[0].shift));
}

// The format a frame of FFmpeg's format converts to when the player reads none of that format, as
// close to it as the player reads
AVPixelFormat nearest_readable(AVPixelFormat format) {
	const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(format);
	if (!d || (d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BAYER | AV_PIX_FMT_FLAG_ALPHA)))
		return AV_PIX_FMT_BGRA;
	int depth = 0;
	for (int i = 0; i < d->nb_components; i++)
		depth = std::max(depth, d->comp[i].depth);
	return depth > 8 ? AV_PIX_FMT_YUV444P16LE : AV_PIX_FMT_YUV444P;
}

int plane_count(const tegu_video_format& f) {
	switch (f.layout) {
	case TEGU_LAYOUT_PLANAR:
		return 3;
	case TEGU_LAYOUT_SEMIPLANAR:
		return 2;
	default:
		return 1;
	}
}

// Runs the code while the decoder's device context is locked, as FFmpeg locks it while it decodes
template <typename F>
void with_device_lock(const AVFrame* frame, F&& code) {
	auto* frames = reinterpret_cast<const AVHWFramesContext*>(frame->hw_frames_ctx->data);
	auto* hwctx = static_cast<AVD3D11VADeviceContext*>(frames->device_ctx->hwctx);
	hwctx->lock(hwctx->lock_ctx);
	code();
	hwctx->unlock(hwctx->lock_ctx);
}

}

std::optional<video_output> video_output::for_gpu(AVPixelFormat sw_format, int width, int height) {
	video_output out;
	if (sw_format == AV_PIX_FMT_NV12)
		out.m_format = vf::gpu_nv12;
	else if (sw_format == AV_PIX_FMT_P010LE)
		out.m_format = vf::gpu_p010;
	else
		return std::nullopt;
	out.m_av_format = sw_format;
	out.m_width = width;
	out.m_height = height;
	return out;
}

video_output video_output::for_memory(AVPixelFormat format, int width, int height) {
	video_output out;
	std::optional<tegu_video_format> same = same_format(format);
	out.m_av_format = same ? format : nearest_readable(format);
	out.m_format = same ? *same : *same_format(out.m_av_format);
	out.m_width = width;
	out.m_height = height;
	return out;
}

bool video_output::deliver(const AVFrame* frame, tegu_video_frame& out) {
	// Decoded on the GPU into the decoder's texture array, and copied from there on the GPU
	if (m_format.gpu && frame->format == AV_PIX_FMT_D3D11) {
		auto* target = static_cast<ID3D11Texture2D*>(out.texture);
		auto* source = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
		UINT index = UINT(reinterpret_cast<intptr_t>(frame->data[1]));
		if (!target || !source)
			return false;
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
		target->GetDevice(&device);
		device->GetImmediateContext(&context);
		D3D11_BOX box = {0, 0, 0, UINT(m_width + 1) & ~1u, UINT(m_height + 1) & ~1u, 1};
		with_device_lock(frame, [&] { context->CopySubresourceRegion(target, 0, 0, 0, 0, source, index, &box); });
		return true;
	}

	if (!convert(frame))
		return false;
	if (m_format.gpu)
		return upload(out);
	for (int p = 0; p < plane_count(m_format); p++) {
		out.planes[p] = m_held->data[p];
		out.strides[p] = uint32_t(m_held->linesize[p]);
	}
	return true;
}

bool video_output::convert(const AVFrame* frame) {
	av_frame_unref(m_held.get());
	bool same = frame->format == m_av_format && frame->width == m_width && frame->height == m_height;
	for (int p = 0; same && p < AV_NUM_DATA_POINTERS; p++)
		same = frame->linesize[p] >= 0;
	if (same)
		return av_frame_ref(m_held.get(), frame) >= 0;

	if (!m_sws || m_sws_from != frame->format || m_sws_width != frame->width || m_sws_height != frame->height) {
		m_sws.reset(sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format), m_width, m_height, m_av_format, SWS_BICUBIC, nullptr, nullptr, nullptr));
		m_sws_from = frame->format;
		m_sws_width = frame->width;
		m_sws_height = frame->height;
	}
	m_held->format = m_av_format;
	m_held->width = m_width;
	m_held->height = m_height;
	if (!m_sws || av_frame_get_buffer(m_held.get(), 0) < 0)
		return false;
	return sws_scale(m_sws.get(), frame->data, frame->linesize, 0, frame->height, m_held->data, m_held->linesize) == m_height;
}

// The planes of an NV12 or P010 texture come one after the other in one block with one row pitch
bool video_output::upload(tegu_video_frame& out) {
	auto* target = static_cast<ID3D11Texture2D*>(out.texture);
	if (!target)
		return false;
	int bytes = m_format.bit_depth > 8 ? 2 : 1;
	size_t pitch = size_t((m_width + 1) & ~1) * size_t(bytes);
	size_t luma_rows = size_t((m_height + 1) & ~1);
	size_t chroma_rows = luma_rows / 2;
	m_upload.assign(pitch * (luma_rows + chroma_rows), 0);
	size_t row_bytes = size_t(m_width) * size_t(bytes);
	for (int y = 0; y < m_height; y++)
		std::memcpy(m_upload.data() + size_t(y) * pitch, m_held->data[0] + ptrdiff_t(y) * m_held->linesize[0], row_bytes);
	size_t chroma_bytes = size_t((m_width + 1) / 2) * 2 * size_t(bytes);
	for (int y = 0; y < (m_height + 1) / 2; y++)
		std::memcpy(m_upload.data() + (luma_rows + size_t(y)) * pitch, m_held->data[1] + ptrdiff_t(y) * m_held->linesize[1], chroma_bytes);

	Microsoft::WRL::ComPtr<ID3D11Device> device;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
	target->GetDevice(&device);
	device->GetImmediateContext(&context);
	context->UpdateSubresource(target, 0, nullptr, m_upload.data(), UINT(pitch), 0);
	return true;
}

}
