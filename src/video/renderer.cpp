// Setting up the device and the swap chain, and drawing the converted frame into the window

#include "video/renderer.hpp"

#include "util/png_file.hpp"
#include "video/d3d11_device.hpp"
#include "video/shader_params.hpp"

#include "shaders/ps_convert_planar.h"
#include "shaders/ps_convert_rgb.h"
#include "shaders/ps_convert_semiplanar.h"
#include "shaders/ps_picture.h"
#include "shaders/ps_scale.h"
#include "shaders/vs_main.h"

#include <d3d10.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

constexpr UINT swap_chain_flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

bool create_constant_buffer(ID3D11Device* device, UINT size, ComPtr<ID3D11Buffer>& out) {
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = size;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	return SUCCEEDED(device->CreateBuffer(&desc, nullptr, &out));
}

}

renderer::renderer() = default;

renderer::~renderer() {
	if (m_frame_waitable)
		CloseHandle(m_frame_waitable);
}

bool renderer::create(HWND window) {
	m_window = window;

	if (!create_video_device(nullptr, m_device, m_context))
		return false;

	// Decoder threads use the immediate context too
	ComPtr<ID3D10Multithread> multithread;
	if (SUCCEEDED(m_context.As(&multithread)))
		multithread->SetMultithreadProtected(TRUE);

	// Swap chain, with ten bits per channel where possible, which HDR needs
	ComPtr<IDXGIDevice> dxgi_device;
	ComPtr<IDXGIAdapter> adapter;
	ComPtr<IDXGIFactory2> factory;
	if (FAILED(m_device.As(&dxgi_device)) || FAILED(dxgi_device->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
		return false;

	RECT rc;
	GetClientRect(window, &rc);
	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = UINT(std::max(1L, rc.right - rc.left));
	desc.Height = UINT(std::max(1L, rc.bottom - rc.top));
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = 2;
	desc.Scaling = DXGI_SCALING_STRETCH;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	desc.Flags = swap_chain_flags;
	ComPtr<IDXGISwapChain1> swap_chain;
	for (DXGI_FORMAT format : {DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM}) {
		desc.Format = format;
		if (SUCCEEDED(factory->CreateSwapChainForHwnd(m_device.Get(), window, &desc, nullptr, nullptr, &swap_chain)))
			break;
	}
	if (!swap_chain || FAILED(swap_chain.As(&m_swap_chain)))
		return false;
	m_swap_chain->SetMaximumFrameLatency(1);
	m_frame_waitable = m_swap_chain->GetFrameLatencyWaitableObject();
	factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);

	// Converted frames keep ten bits too where the GPU can draw into them and make their mipmaps
	constexpr UINT image_support = D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_MIP_AUTOGEN | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
	UINT support = 0;
	if (SUCCEEDED(m_device->CheckFormatSupport(DXGI_FORMAT_R10G10B10A2_UNORM, &support)) && (support & image_support) == image_support)
		m_image_format = DXGI_FORMAT_R10G10B10A2_UNORM;
	m_hdr_possible = desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM && m_image_format == DXGI_FORMAT_R10G10B10A2_UNORM;

	// Pipeline state
	if (FAILED(m_device->CreateVertexShader(g_vs_main, sizeof(g_vs_main), nullptr, &m_vs)) ||
		FAILED(m_device->CreatePixelShader(g_ps_convert_semiplanar, sizeof(g_ps_convert_semiplanar), nullptr, &m_ps_convert_semiplanar)) ||
		FAILED(m_device->CreatePixelShader(g_ps_convert_planar, sizeof(g_ps_convert_planar), nullptr, &m_ps_convert_planar)) ||
		FAILED(m_device->CreatePixelShader(g_ps_convert_rgb, sizeof(g_ps_convert_rgb), nullptr, &m_ps_convert_rgb)) ||
		FAILED(m_device->CreatePixelShader(g_ps_scale, sizeof(g_ps_scale), nullptr, &m_ps_scale)) ||
		FAILED(m_device->CreatePixelShader(g_ps_picture, sizeof(g_ps_picture), nullptr, &m_ps_picture)))
		return false;

	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	if (FAILED(m_device->CreateSamplerState(&sampler, &m_sampler)))
		return false;

	if (!create_constant_buffer(m_device.Get(), sizeof(quad_params), m_quad_params) ||
		!create_constant_buffer(m_device.Get(), sizeof(convert_params), m_convert_params) ||
		!create_constant_buffer(m_device.Get(), sizeof(scale_params), m_scale_params))
		return false;

	create_target();
	refresh_display();
	return true;
}

bool renderer::lost() const {
	return m_device && m_device->GetDeviceRemovedReason() != S_OK;
}

void renderer::clear() {
	m_source.lay = layout::none;
	av_frame_unref(m_shared_frame.get());
	m_shared_views[0].Reset();
	m_shared_views[1].Reset();
	m_image = {};
	apply_output();
}

void renderer::window_changed() {
	resize_swap_chain();
	refresh_display();
}

void renderer::set_options(const video_options& options) {
	m_options = options;
	if (apply_output() && has_frame() && !convert(m_image, m_output))
		clear();
}

void renderer::resize_swap_chain() {
	if (!m_swap_chain)
		return;
	RECT rc;
	GetClientRect(m_window, &rc);
	UINT width = UINT(std::max(1L, rc.right - rc.left));
	UINT height = UINT(std::max(1L, rc.bottom - rc.top));
	if (width == m_target_width && height == m_target_height)
		return;

	m_target.Reset();
	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	if (SUCCEEDED(m_swap_chain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_chain_flags)))
		create_target();
}

void renderer::create_target() {
	ComPtr<ID3D11Texture2D> buffer;
	if (FAILED(m_swap_chain->GetBuffer(0, IID_PPV_ARGS(&buffer))))
		return;
	D3D11_TEXTURE2D_DESC desc;
	buffer->GetDesc(&desc);
	if (FAILED(m_device->CreateRenderTargetView(buffer.Get(), nullptr, &m_target)))
		return;
	m_target_width = desc.Width;
	m_target_height = desc.Height;
}

void renderer::wait_ready() {
	if (m_frame_waitable)
		WaitForSingleObjectEx(m_frame_waitable, 100, TRUE);
}

void renderer::draw() {
	if (!m_target)
		return;
	if (m_display_factory && !m_display_factory->IsCurrent())
		refresh_display();
	draw_view(m_target.Get(), m_target_width, m_target_height, m_image);
	m_swap_chain->Present(1, 0);
}

void renderer::draw_view(ID3D11RenderTargetView* target, UINT width, UINT height, const image& frame) {
	const float black[4] = {0, 0, 0, 1};
	m_context->ClearRenderTargetView(target, black);

	if (has_frame()) {
		// Fit the displayed size into the window
		double display_width, display_height;
		display_size(display_width, display_height);
		double scale = std::min(width / display_width, height / display_height);
		double w = std::round(display_width * scale);
		double h = std::round(display_height * scale);
		D3D11_VIEWPORT viewport = {float(std::floor((width - w) / 2)), float(std::floor((height - h) / 2)), float(w), float(h), 0, 1};
		draw_frame(target, viewport, frame);
	} else if (m_picture_visible && m_picture.view) {
		// At its own size, but no more than half the window's smaller side
		double scale = std::min(1.0, std::min(width, height) / 2.0 / std::max(m_picture.width, m_picture.height));
		double w = std::round(m_picture.width * scale);
		double h = std::round(m_picture.height * scale);
		D3D11_VIEWPORT viewport = {float(std::floor((width - w) / 2)), float(std::floor((height - h) / 2)), float(w), float(h), 0, 1};
		ID3D11ShaderResourceView* views[3] = {m_picture.view.Get()};
		draw_quad(target, viewport, m_ps_picture.Get(), m_scale_params.Get(), views, {1, 1}, 0);
	}
}

void renderer::draw_frame(ID3D11RenderTargetView* target, const D3D11_VIEWPORT& viewport, const image& frame) {
	// The chosen filter when the frame grows on both axes, else trilinear through the mipmaps
	double width = frame.width;
	double height = frame.height;
	if (m_source.rotation & 1)
		std::swap(width, height);
	scale_params params = {scale_params::shrink};
	if (viewport.Width >= width && viewport.Height >= height) {
		switch (m_options.upscale) {
		case upscale_filter::catmull_rom:
			params.filter = scale_params::catmull_rom;
			break;
		case upscale_filter::bilinear:
			params.filter = scale_params::bilinear;
			break;
		case upscale_filter::nearest:
			params.filter = scale_params::nearest;
			break;
		}
	}
	m_context->UpdateSubresource(m_scale_params.Get(), 0, nullptr, &params, 0, 0);

	ID3D11ShaderResourceView* views[3] = {frame.view.Get()};
	draw_quad(target, viewport, m_ps_scale.Get(), m_scale_params.Get(), views, {1, 1}, m_source.rotation);
}

void renderer::draw_quad(ID3D11RenderTargetView* target, const D3D11_VIEWPORT& viewport, ID3D11PixelShader* ps, ID3D11Buffer* ps_params, ID3D11ShaderResourceView* const (&views)[3], std::array<float, 2> uv_scale, int rotation) {
	quad_params params = {{uv_scale[0], uv_scale[1]}, float(rotation), 0};
	m_context->UpdateSubresource(m_quad_params.Get(), 0, nullptr, &params, 0, 0);

	// A texture can't be read while it is the target, as an image is while being converted
	ID3D11ShaderResourceView* unbound[3] = {};
	m_context->PSSetShaderResources(0, 3, unbound);

	m_context->OMSetRenderTargets(1, &target, nullptr);
	m_context->RSSetViewports(1, &viewport);
	m_context->IASetInputLayout(nullptr);
	m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	m_context->VSSetShader(m_vs.Get(), nullptr, 0);
	m_context->VSSetConstantBuffers(0, 1, m_quad_params.GetAddressOf());
	m_context->PSSetShader(ps, nullptr, 0);
	m_context->PSSetConstantBuffers(1, 1, &ps_params);
	m_context->PSSetShaderResources(0, 3, views);
	m_context->PSSetSamplers(0, 1, m_sampler.GetAddressOf());
	m_context->Draw(4, 0);
}

bool renderer::save_frame(const wchar_t* path) {
	if (!has_frame())
		return false;
	double display_width, display_height;
	display_size(display_width, display_height);
	UINT width = UINT(std::lround(display_width));
	UINT height = UINT(std::lround(display_height));
	return save_image(path, width, height, [&](ID3D11RenderTargetView* target, const image& frame) {
		draw_frame(target, {0, 0, float(width), float(height), 0, 1}, frame);
	});
}

bool renderer::save_view(const wchar_t* path) {
	if (!m_target)
		return false;
	return save_image(path, m_target_width, m_target_height, [&](ID3D11RenderTargetView* target, const image& frame) {
		draw_view(target, m_target_width, m_target_height, frame);
	});
}

bool renderer::save_image(const wchar_t* path, UINT width, UINT height, const std::function<void(ID3D11RenderTargetView*, const image&)>& draw_into) {
	// PNG files hold SDR, so a frame shown in HDR gets converted again for them
	image sdr;
	const image* frame = &m_image;
	if (m_output.hdr && has_frame()) {
		if (!convert(sdr, {.sdr_white = double(m_options.sdr_white)}))
			return false;
		frame = &sdr;
	}

	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET;
	ComPtr<ID3D11Texture2D> picture;
	ComPtr<ID3D11RenderTargetView> target;
	if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &picture)) || FAILED(m_device->CreateRenderTargetView(picture.Get(), nullptr, &target)))
		return false;
	draw_into(target.Get(), *frame);

	// Read the pixels back
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &staging)))
		return false;
	m_context->CopyResource(staging.Get(), picture.Get());
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	bool written = write_png(path, static_cast<const uint8_t*>(mapped.pData), width, height, mapped.RowPitch);
	m_context->Unmap(staging.Get(), 0);
	return written;
}

void renderer::set_picture(const pixel_image& picture) {
	int width = picture.width;
	int height = picture.height;

	// Premultiplied, so drawing it over black needs no blending
	std::vector<uint32_t> premultiplied(picture.pixels.size());
	for (size_t i = 0; i < premultiplied.size(); i++) {
		uint32_t p = picture.pixels[i];
		uint32_t a = p >> 24;
		auto scale = [&](uint32_t c) { return (c * a + 127) / 255; };
		premultiplied[i] = (a << 24) | (scale((p >> 16) & 0xff) << 16) | (scale((p >> 8) & 0xff) << 8) | scale(p & 0xff);
	}
	if (!ensure_plane(m_picture, DXGI_FORMAT_B8G8R8A8_UNORM, UINT(width), UINT(height)))
		return;
	write_plane(m_picture, reinterpret_cast<const uint8_t*>(premultiplied.data()), width * 4, UINT(width) * 4);
}

void renderer::show_picture(bool show) {
	m_picture_visible = show;
}

bool renderer::has_frame() const {
	return m_source.lay != layout::none && m_source.width > 0 && m_source.height > 0;
}

void renderer::display_size(double& width, double& height) const {
	width = m_source.width;
	height = m_source.height;
	if (m_source.sample_aspect.num > 0 && m_source.sample_aspect.den > 0)
		width *= av_q2d(m_source.sample_aspect);
	if (m_source.rotation & 1)
		std::swap(width, height);
}

bool renderer::ensure_plane(plane& p, DXGI_FORMAT format, UINT width, UINT height) {
	if (p.texture && p.format == format && p.width == width && p.height == height)
		return true;

	p = {};
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &p.texture)) || FAILED(m_device->CreateShaderResourceView(p.texture.Get(), nullptr, &p.view))) {
		p = {};
		return false;
	}
	p.format = format;
	p.width = width;
	p.height = height;
	return true;
}

void renderer::write_plane(plane& p, const uint8_t* data, int linesize, UINT row_bytes) {
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(m_context->Map(p.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return;
	auto* dst = static_cast<uint8_t*>(mapped.pData);
	for (UINT y = 0; y < p.height; y++)
		std::memcpy(dst + size_t(y) * mapped.RowPitch, data + ptrdiff_t(y) * linesize, row_bytes);
	m_context->Unmap(p.texture.Get(), 0);
}

}
