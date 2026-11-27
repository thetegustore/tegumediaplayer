// Uploading frames and converting them for the output

#include "video/renderer.hpp"

#include "video/color_matrix.hpp"
#include "video/shader_params.hpp"

#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace tegu {

void renderer::upload(const video_frame& frame, int rotation) {
	bool uploaded = !frame.empty() && (frame.format.gpu ? upload_shared(frame) : upload_memory(frame));
	if (!uploaded) {
		clear();
		return;
	}
	if (!m_source.shared)
		m_shared_frame.clear();
	m_source.width = frame.width;
	m_source.height = frame.height;
	m_source.pixel_aspect = frame.pixel_aspect;
	m_source.rotation = rotation & 3;
	m_source.color = describe_color(frame.color);

	apply_output();
	if (!convert(m_image, m_output))
		clear();
}

bool renderer::upload_memory(const video_frame& frame) {
	const video_format& f = frame.format;
	UINT width = UINT(frame.width);
	UINT height = UINT(frame.height);
	UINT chroma_width = f.chroma_width(width);
	UINT chroma_height = f.chroma_height(height);
	UINT b = UINT(f.sample_bytes());
	DXGI_FORMAT one = b == 2 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
	DXGI_FORMAT two = b == 2 ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;
	auto plane_data = [&](int p) { return frame.pixels.data() + frame.offsets[size_t(p)]; };
	auto stride = [&](int p) { return int(frame.strides[size_t(p)]); };

	bool ok = false;
	switch (f.layout) {
	case TEGU_LAYOUT_SEMIPLANAR:
		ok = ensure_plane(m_planes[0], one, width, height) && ensure_plane(m_planes[1], two, chroma_width, chroma_height);
		if (ok) {
			write_plane(m_planes[0], plane_data(0), stride(0), width * b);
			write_plane(m_planes[1], plane_data(1), stride(1), chroma_width * 2 * b);
		}
		m_source.lay = layout::semiplanar;
		break;
	case TEGU_LAYOUT_PLANAR:
		ok = ensure_plane(m_planes[0], one, width, height) && ensure_plane(m_planes[1], one, chroma_width, chroma_height) && ensure_plane(m_planes[2], one, chroma_width, chroma_height);
		if (ok) {
			write_plane(m_planes[0], plane_data(0), stride(0), width * b);
			write_plane(m_planes[1], plane_data(1), stride(1), chroma_width * b);
			write_plane(m_planes[2], plane_data(2), stride(2), chroma_width * b);
		}
		m_source.lay = layout::planar;
		break;
	case TEGU_LAYOUT_BGRA:
	case TEGU_LAYOUT_X2BGR10:
		ok = ensure_plane(m_planes[0], f.layout == TEGU_LAYOUT_BGRA ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R10G10B10A2_UNORM, width, height);
		if (ok)
			write_plane(m_planes[0], plane_data(0), stride(0), width * 4);
		m_source.lay = layout::rgb;
		break;
	default:
		break;
	}
	if (!ok)
		return false;

	if (m_source.lay != layout::rgb) {
		yuv_sampling sampling = {f.depth, int(b) * 8, f.shift};
		m_source.yuv = yuv_to_rgb_matrix(frame.color.matrix, frame.color.full_range, frame.width, frame.height, sampling);
		m_source.chroma = chroma_siting(frame.color.chroma_location, f.chroma_shift_x, f.chroma_shift_y, {width, height}, {chroma_width, chroma_height});
	}
	m_source.uv_scale = {1, 1};
	m_source.shared = false;
	return true;
}

bool renderer::upload_shared(const video_frame& frame) {
	ID3D11Texture2D* texture = frame.texture.Get();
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

	// The renderer keeps the texture and its lock, to convert the frame again when the options change
	m_shared_frame.texture = frame.texture;
	m_shared_frame.texture_lock = frame.texture_lock;
	m_shared_views[0] = std::move(views[0]);
	m_shared_views[1] = std::move(views[1]);
	m_source.shared = true;
	if (rgb) {
		m_source.uv_scale = {1, 1};
		m_source.lay = layout::rgb;
		return true;
	}
	m_source.yuv = yuv_to_rgb_matrix(frame.color.matrix, frame.color.full_range, frame.width, frame.height, sampling);
	m_source.uv_scale = {float(frame.width) / float(desc.Width), float(frame.height) / float(desc.Height)};
	m_source.chroma = chroma_siting(frame.color.chroma_location, 1, 1, {desc.Width, desc.Height}, {desc.Width / 2, desc.Height / 2});
	m_source.lay = layout::semiplanar;
	return true;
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
	if (m_source.shared) {
		views[0] = m_shared_views[0].Get();
		views[1] = m_shared_views[1].Get();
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
