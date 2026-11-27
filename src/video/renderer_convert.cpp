// Uploading frames and converting them for the output

#include "video/renderer.hpp"

#include "video/color_matrix.hpp"
#include "video/shader_params.hpp"

#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

// How the shaders can read a software pixel format directly, with the bytes per sample
struct sw_layout {
	enum kind { unsupported, semiplanar, planar, rgb } kind = unsupported;
	int bytes = 1;
	DXGI_FORMAT rgb_format = DXGI_FORMAT_UNKNOWN;
};

sw_layout classify(const AVPixFmtDescriptor* d) {
	if (!d)
		return {};
	constexpr uint64_t unreadable = AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_FLOAT | AV_PIX_FMT_FLAG_BAYER;
	if (d->flags & unreadable)
		return {};

	if (d->flags & AV_PIX_FMT_FLAG_RGB) {
		AVPixelFormat id = av_pix_fmt_desc_get_id(d);
		if (id == AV_PIX_FMT_BGRA || id == AV_PIX_FMT_BGR0)
			return {sw_layout::rgb, 4, DXGI_FORMAT_B8G8R8A8_UNORM};
		return id == AV_PIX_FMT_X2BGR10 ? sw_layout{sw_layout::rgb, 4, DXGI_FORMAT_R10G10B10A2_UNORM} : sw_layout{};
	}

	if (d->nb_components < 3)
		return {};
	int depth = d->comp[0].depth;
	if (depth < 8 || depth > 16 || d->comp[1].depth != depth || d->comp[2].depth != depth)
		return {};
	int bytes = depth > 8 ? 2 : 1;

	const AVComponentDescriptor& y = d->comp[0];
	const AVComponentDescriptor& cb = d->comp[1];
	const AVComponentDescriptor& cr = d->comp[2];
	if (y.plane != 0 || y.step != bytes || y.offset != 0 || cb.shift != y.shift || cr.shift != y.shift)
		return {};
	if (cb.plane == 1 && cr.plane == 2 && cb.step == bytes && cr.step == bytes && cb.offset == 0 && cr.offset == 0)
		return {sw_layout::planar, bytes};
	if (cb.plane == 1 && cr.plane == 1 && cb.step == 2 * bytes && cr.step == 2 * bytes && cb.offset == 0 && cr.offset == bytes)
		return {sw_layout::semiplanar, bytes};
	return {};
}

// The format a software frame converts to when the shaders can't read it
AVPixelFormat conversion_target(const AVPixFmtDescriptor* d) {
	if (!d || (d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BAYER)))
		return AV_PIX_FMT_BGRA;
	int depth = 0;
	for (int i = 0; i < d->nb_components; i++)
		depth = std::max(depth, d->comp[i].depth);
	return depth > 8 ? AV_PIX_FMT_YUV444P16LE : AV_PIX_FMT_YUV444P;
}

}

void renderer::upload(const AVFrame* frame, int rotation) {
	bool uploaded;
	if (frame->format != AV_PIX_FMT_D3D11)
		uploaded = upload_sw(frame);
	else
		uploaded = frame->hw_frames_ctx ? upload_hw(frame) : upload_shared(frame);
	if (!uploaded) {
		clear();
		return;
	}
	if (!m_source.shared)
		av_frame_unref(m_shared_frame.get());
	m_source.width = frame->width;
	m_source.height = frame->height;
	m_source.sample_aspect = frame->sample_aspect_ratio;
	m_source.rotation = rotation & 3;
	m_source.color = describe_color(frame);

	apply_output();
	if (!convert(m_image, m_output))
		clear();
}

bool renderer::upload_hw(const AVFrame* frame) {
	auto* frames = reinterpret_cast<AVHWFramesContext*>(frame->hw_frames_ctx->data);
	auto* device_ctx = static_cast<AVD3D11VADeviceContext*>(frames->device_ctx->hwctx);

	// Decoded on a device that was lost, before this renderer took its place
	if (device_ctx->device != m_device.Get())
		return false;

	// The views read a semiplanar surface's luma and chroma apart, and an RGB surface as a whole
	DXGI_FORMAT format, luma, chroma = DXGI_FORMAT_UNKNOWN;
	switch (frames->sw_format) {
	case AV_PIX_FMT_NV12:
		format = DXGI_FORMAT_NV12, luma = DXGI_FORMAT_R8_UNORM, chroma = DXGI_FORMAT_R8G8_UNORM;
		break;
	case AV_PIX_FMT_P010:
		format = DXGI_FORMAT_P010, luma = DXGI_FORMAT_R16_UNORM, chroma = DXGI_FORMAT_R16G16_UNORM;
		break;
	case AV_PIX_FMT_P012:
	case AV_PIX_FMT_P016:
		format = DXGI_FORMAT_P016, luma = DXGI_FORMAT_R16_UNORM, chroma = DXGI_FORMAT_R16G16_UNORM;
		break;
	case AV_PIX_FMT_BGRA:
		format = luma = DXGI_FORMAT_B8G8R8A8_UNORM;
		break;
	case AV_PIX_FMT_X2BGR10:
		format = luma = DXGI_FORMAT_R10G10B10A2_UNORM;
		break;
	default: {
		// Surface layouts the shaders don't read go through system memory
		av::frame_ptr sw(av_frame_alloc());
		if (av_hwframe_transfer_data(sw.get(), frame, 0) < 0)
			return false;
		av_frame_copy_props(sw.get(), frame);
		return upload_sw(sw.get());
	}
	}

	// Copy the decoder's surface into a texture the shaders can read. Semiplanar textures have an even
	// size.
	bool rgb = chroma == DXGI_FORMAT_UNKNOWN;
	UINT width = rgb ? UINT(frame->width) : UINT(frame->width + 1) & ~1u;
	UINT height = rgb ? UINT(frame->height) : UINT(frame->height + 1) & ~1u;
	D3D11_TEXTURE2D_DESC desc = {};
	if (m_hw_texture)
		m_hw_texture->GetDesc(&desc);
	if (!m_hw_texture || desc.Format != format || desc.Width != width || desc.Height != height) {
		m_hw_texture.Reset();
		desc = {};
		desc.Width = width;
		desc.Height = height;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = format;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_hw_texture)))
			return false;
		set_hw_views(luma, chroma);
	}

	auto* surface = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
	auto index = UINT(reinterpret_cast<intptr_t>(frame->data[1]));
	D3D11_BOX box = {0, 0, 0, width, height, 1};
	device_ctx->lock(device_ctx->lock_ctx);
	m_context->CopySubresourceRegion(m_hw_texture.Get(), 0, 0, 0, 0, surface, index, &box);
	device_ctx->unlock(device_ctx->lock_ctx);

	m_source.hw = true;
	m_source.shared = false;
	if (rgb) {
		m_source.uv_scale = {1, 1};
		m_source.lay = layout::rgb;
		return true;
	}
	const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(frames->sw_format);
	yuv_sampling sampling = {d->comp[0].depth, d->comp[0].depth > 8 ? 16 : 8, d->comp[0].shift};
	m_source.yuv = yuv_to_rgb_matrix(frame->colorspace, frame->color_range, frame->width, frame->height, sampling);
	m_source.uv_scale = {float(frame->width) / float(width), float(frame->height) / float(height)};
	m_source.chroma = chroma_siting(frame->chroma_location, 1, 1, {width, height}, {width / 2, height / 2});
	m_source.lay = layout::semiplanar;
	return true;
}

bool renderer::upload_sw(const AVFrame* frame) {
	const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(AVPixelFormat(frame->format));
	sw_layout lay = classify(d);

	if (lay.kind == sw_layout::unsupported) {
		AVPixelFormat target = conversion_target(d);
		m_sws.reset(sws_getCachedContext(m_sws.release(), frame->width, frame->height, AVPixelFormat(frame->format), frame->width, frame->height, target, SWS_BILINEAR, nullptr, nullptr, nullptr));
		if (!m_sws)
			return false;
		AVFrame* c = m_converted.get();
		if (!c || c->width != frame->width || c->height != frame->height || c->format != target) {
			m_converted.reset(av_frame_alloc());
			c = m_converted.get();
			c->width = frame->width;
			c->height = frame->height;
			c->format = target;
			if (av_frame_get_buffer(c, 0) < 0) {
				m_converted.reset();
				return false;
			}
		}
		sws_scale(m_sws.get(), frame->data, frame->linesize, 0, frame->height, c->data, c->linesize);
		c->colorspace = frame->colorspace;
		c->color_range = frame->color_range;
		frame = c;
		d = av_pix_fmt_desc_get(target);
		lay = classify(d);
	}

	UINT width = UINT(frame->width);
	UINT height = UINT(frame->height);
	UINT chroma_width = UINT(AV_CEIL_RSHIFT(frame->width, d->log2_chroma_w));
	UINT chroma_height = UINT(AV_CEIL_RSHIFT(frame->height, d->log2_chroma_h));
	DXGI_FORMAT one = lay.bytes == 2 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
	DXGI_FORMAT two = lay.bytes == 2 ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;
	UINT b = UINT(lay.bytes);

	bool ok = false;
	switch (lay.kind) {
	case sw_layout::semiplanar:
		ok = ensure_plane(m_planes[0], one, width, height) && ensure_plane(m_planes[1], two, chroma_width, chroma_height);
		if (ok) {
			write_plane(m_planes[0], frame->data[0], frame->linesize[0], width * b);
			write_plane(m_planes[1], frame->data[1], frame->linesize[1], chroma_width * 2 * b);
		}
		m_source.lay = layout::semiplanar;
		break;
	case sw_layout::planar:
		ok = ensure_plane(m_planes[0], one, width, height) && ensure_plane(m_planes[1], one, chroma_width, chroma_height) && ensure_plane(m_planes[2], one, chroma_width, chroma_height);
		if (ok) {
			write_plane(m_planes[0], frame->data[0], frame->linesize[0], width * b);
			write_plane(m_planes[1], frame->data[1], frame->linesize[1], chroma_width * b);
			write_plane(m_planes[2], frame->data[2], frame->linesize[2], chroma_width * b);
		}
		m_source.lay = layout::planar;
		break;
	case sw_layout::rgb:
		ok = ensure_plane(m_planes[0], lay.rgb_format, width, height);
		if (ok)
			write_plane(m_planes[0], frame->data[0], frame->linesize[0], width * 4);
		m_source.lay = layout::rgb;
		break;
	case sw_layout::unsupported:
		break;
	}
	if (!ok)
		return false;

	if (m_source.lay != layout::rgb) {
		yuv_sampling sampling = {d->comp[0].depth, lay.bytes * 8, d->comp[0].shift};
		m_source.yuv = yuv_to_rgb_matrix(frame->colorspace, frame->color_range, frame->width, frame->height, sampling);
		m_source.chroma = chroma_siting(frame->chroma_location, d->log2_chroma_w, d->log2_chroma_h, {width, height}, {chroma_width, chroma_height});
	}
	m_source.uv_scale = {1, 1};
	m_source.hw = false;
	m_source.shared = false;
	return true;
}

bool renderer::upload_shared(const AVFrame* frame) {
	auto* texture = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
	ComPtr<ID3D11Device> device;
	texture->GetDevice(&device);

	// Drawn on a device that was lost, before this renderer took its place
	if (device.Get() != m_device.Get())
		return false;

	D3D11_TEXTURE2D_DESC desc;
	texture->GetDesc(&desc);
	DXGI_FORMAT luma, chroma = DXGI_FORMAT_UNKNOWN;
	yuv_sampling sampling;
	switch (desc.Format) {
	case DXGI_FORMAT_NV12:
		luma = DXGI_FORMAT_R8_UNORM, chroma = DXGI_FORMAT_R8G8_UNORM;
		sampling = {8, 8, 0};
		break;
	case DXGI_FORMAT_P010:
		luma = DXGI_FORMAT_R16_UNORM, chroma = DXGI_FORMAT_R16G16_UNORM;
		sampling = {10, 16, 6};
		break;
	case DXGI_FORMAT_B8G8R8A8_UNORM:
	case DXGI_FORMAT_R10G10B10A2_UNORM:
		luma = desc.Format;
		break;
	default:
		return false;
	}

	// The shaders read the plugin's texture itself, through views of its planes
	D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
	view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	view.Texture2D.MipLevels = 1;
	ComPtr<ID3D11ShaderResourceView> views[2];
	view.Format = luma;
	if (FAILED(m_device->CreateShaderResourceView(texture, &view, &views[0])))
		return false;
	bool rgb = chroma == DXGI_FORMAT_UNKNOWN;
	view.Format = chroma;
	if (!rgb && FAILED(m_device->CreateShaderResourceView(texture, &view, &views[1])))
		return false;

	// The renderer keeps the frame, and with it the texture, to convert it again when the options
	// change
	av_frame_unref(m_shared_frame.get());
	if (av_frame_ref(m_shared_frame.get(), frame) < 0)
		return false;
	m_shared_views[0] = std::move(views[0]);
	m_shared_views[1] = std::move(views[1]);
	m_source.hw = true;
	m_source.shared = true;
	if (rgb) {
		m_source.uv_scale = {1, 1};
		m_source.lay = layout::rgb;
		return true;
	}
	m_source.yuv = yuv_to_rgb_matrix(frame->colorspace, frame->color_range, frame->width, frame->height, sampling);
	m_source.uv_scale = {float(frame->width) / float(desc.Width), float(frame->height) / float(desc.Height)};
	m_source.chroma = chroma_siting(frame->chroma_location, 1, 1, {desc.Width, desc.Height}, {desc.Width / 2, desc.Height / 2});
	m_source.lay = layout::semiplanar;
	return true;
}

void renderer::set_hw_views(DXGI_FORMAT luma, DXGI_FORMAT chroma) {
	D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
	view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	view.Texture2D.MipLevels = 1;
	view.Format = luma;
	m_hw_views[0].Reset();
	m_hw_views[1].Reset();
	m_device->CreateShaderResourceView(m_hw_texture.Get(), &view, &m_hw_views[0]);
	if (chroma == DXGI_FORMAT_UNKNOWN)
		return;
	view.Format = chroma;
	m_device->CreateShaderResourceView(m_hw_texture.Get(), &view, &m_hw_views[1]);
}

bool renderer::ensure_image(image& img, UINT width, UINT height) {
	if (img.texture && img.width == width && img.height == height)
		return true;

	img = {};
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 0; // the full chain
	desc.ArraySize = 1;
	desc.Format = m_image_format;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &img.texture)) ||
		FAILED(m_device->CreateRenderTargetView(img.texture.Get(), nullptr, &img.target)) ||
		FAILED(m_device->CreateShaderResourceView(img.texture.Get(), nullptr, &img.view))) {
		img = {};
		return false;
	}
	img.width = width;
	img.height = height;
	return true;
}

bool renderer::convert(image& out, const display_output& output) {
	if (!ensure_image(out, UINT(m_source.width), UINT(m_source.height)))
		return false;

	color_conversion c = plan_conversion(m_source.color, output);
	convert_params params = {};
	std::memcpy(params.yuv_rows, m_source.yuv.data(), sizeof(params.yuv_rows));
	for (int row = 0; row < 3; row++) {
		for (int col = 0; col < 3; col++)
			params.gamut_rows[row * 4 + col] = c.gamut[size_t(row * 3 + col)];
	}
	for (int axis = 0; axis < 2; axis++) {
		params.chroma_scale[axis] = m_source.chroma.scale[size_t(axis)];
		params.chroma_offset[axis] = m_source.chroma.offset[size_t(axis)];
	}
	params.transfer = c.transfer;
	params.output_pq = output.hdr ? 1 : 0;
	params.sdr_white = float(output.sdr_white);
	params.hlg_peak = c.hlg_peak;
	params.tone_source = c.tone_source;
	params.tone_target = c.tone_target;
	params.brightness = c.brightness;
	m_context->UpdateSubresource(m_convert_params.Get(), 0, nullptr, &params, 0, 0);

	ID3D11ShaderResourceView* views[3] = {};
	if (m_source.hw) {
		views[0] = m_source.shared ? m_shared_views[0].Get() : m_hw_views[0].Get();
		views[1] = m_source.shared ? m_shared_views[1].Get() : m_hw_views[1].Get();
	} else {
		for (int i = 0; i < 3; i++)
			views[i] = m_planes[i].view.Get();
	}
	ID3D11PixelShader* ps = nullptr;
	switch (m_source.lay) {
	case layout::semiplanar:
		ps = m_ps_convert_semiplanar.Get();
		break;
	case layout::planar:
		ps = m_ps_convert_planar.Get();
		break;
	case layout::rgb:
		ps = m_ps_convert_rgb.Get();
		break;
	case layout::none:
		return false;
	}
	D3D11_VIEWPORT viewport = {0, 0, float(out.width), float(out.height), 0, 1};
	draw_quad(out.target.Get(), viewport, ps, m_convert_params.Get(), views, m_source.uv_scale, 0);

	// The mipmaps are made from the full-size level, which can't stay bound as the target
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_context->GenerateMips(out.view.Get());
	return true;
}

}
