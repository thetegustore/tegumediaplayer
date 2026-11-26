#include "dx9on11/device.hpp"

#include "dx9on11/shader.hpp"
#include "dx9on11/texture.hpp"

#include "milkdrop3/shaders/ps_color.h"
#include "milkdrop3/shaders/ps_textured.h"
#include "milkdrop3/shaders/vs_color.h"
#include "milkdrop3/shaders/vs_textured.h"

#include <algorithm>
#include <cfloat>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace dx9on11 {

namespace {

constexpr UINT initial_vertex_buffer_size = 1 << 20;

template <typename T>
void set_owned(T*& slot, T* value) {
	if (value)
		value->AddRef();
	if (slot)
		slot->Release();
	slot = value;
}

D3D11_BLEND blend_factor(DWORD factor, bool alpha) {
	switch (factor) {
	case D3DBLEND_ZERO: return D3D11_BLEND_ZERO;
	case D3DBLEND_SRCCOLOR: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
	case D3DBLEND_INVSRCCOLOR: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
	case D3DBLEND_SRCALPHA: return D3D11_BLEND_SRC_ALPHA;
	case D3DBLEND_INVSRCALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
	case D3DBLEND_DESTALPHA: return D3D11_BLEND_DEST_ALPHA;
	case D3DBLEND_INVDESTALPHA: return D3D11_BLEND_INV_DEST_ALPHA;
	case D3DBLEND_DESTCOLOR: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
	case D3DBLEND_INVDESTCOLOR: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
	default: return D3D11_BLEND_ONE;
	}
}

}

std::unique_ptr<device> device::create(ID3D11Device* d3d11, std::string& error) {
	std::unique_ptr<device> d(new device);
	d->m_device = d3d11;
	d3d11->GetImmediateContext(&d->m_context);

	d->m_vs_color = shader::create(d3d11, g_vs_color, sizeof(g_vs_color), false);
	d->m_vs_textured = shader::create(d3d11, g_vs_textured, sizeof(g_vs_textured), false);
	d->m_ps_color = shader::create(d3d11, g_ps_color, sizeof(g_ps_color), true);
	d->m_ps_textured = shader::create(d3d11, g_ps_textured, sizeof(g_ps_textured), true);
	if (!d->m_vs_color || !d->m_vs_textured || !d->m_ps_color || !d->m_ps_textured) {
		error = "the graphics card can't run the visualizer's shaders";
		return nullptr;
	}

	D3D11_RASTERIZER_DESC raster = {};
	raster.FillMode = D3D11_FILL_SOLID;
	raster.CullMode = D3D11_CULL_NONE;
	raster.DepthClipEnable = TRUE;
	if (FAILED(d3d11->CreateRasterizerState(&raster, &d->m_rasterizer))) {
		error = "the graphics card can't draw the visualizer";
		return nullptr;
	}
	return d;
}

device::~device() {
	for (texture*& t : m_textures)
		set_owned<texture>(t, nullptr);
	set_owned<shader>(m_vertex_shader, nullptr);
	set_owned<shader>(m_pixel_shader, nullptr);
	set_owned<texture>(m_target, nullptr);
	for (shader* s : {m_vs_color, m_vs_textured, m_ps_color, m_ps_textured}) {
		if (s)
			s->Release();
	}
}

void device::SetRenderState(D3DRENDERSTATETYPE state, DWORD value) {
	switch (state) {
	case D3DRS_ALPHABLENDENABLE:
		m_blend = value != 0;
		break;
	case D3DRS_SRCBLEND:
		m_src_blend = value;
		break;
	case D3DRS_DESTBLEND:
		m_dest_blend = value;
		break;
	case D3DRS_POINTSIZE:
		// The value is a float's bits
		std::memcpy(&m_point_size, &value, sizeof(m_point_size));
		break;
	default:
		break;
	}
}

void device::SetSamplerState(DWORD stage, D3DSAMPLERSTATETYPE type, DWORD value) {
	if (stage >= stage_count)
		return;
	sampler_stage& s = m_samplers[stage];
	switch (type) {
	case D3DSAMP_MINFILTER: s.min_filter = value; break;
	case D3DSAMP_MAGFILTER: s.mag_filter = value; break;
	case D3DSAMP_MIPFILTER: s.mip_filter = value; break;
	case D3DSAMP_ADDRESSU: s.address_u = value; break;
	case D3DSAMP_ADDRESSV: s.address_v = value; break;
	case D3DSAMP_ADDRESSW: s.address_w = value; break;
	default: break;
	}
}

void device::SetTexture(DWORD stage, texture* t) {
	if (stage < stage_count)
		set_owned(m_textures[stage], t);
}

void device::SetVertexShader(shader* s) {
	set_owned(m_vertex_shader, s);
}

void device::SetPixelShader(shader* s) {
	set_owned(m_pixel_shader, s);
}

void device::SetFVF(DWORD fvf) {
	m_fvf = fvf;
}

void device::SetRenderTarget(DWORD index, texture* target) {
	if (index != 0)
		return;
	set_owned(m_target, target);

	// A texture drawn into can't stay bound for reading
	ID3D11ShaderResourceView* no_views[stage_count] = {};
	m_context->PSSetShaderResources(0, UINT(stage_count), no_views);
	ID3D11RenderTargetView* view = target ? target->target() : nullptr;
	m_context->OMSetRenderTargets(1, &view, nullptr);
	if (target) {
		D3D11_VIEWPORT viewport = {0, 0, float(target->width()), float(target->height()), 0, 1};
		m_context->RSSetViewports(1, &viewport);
	}
}

void device::GetRenderTarget(DWORD index, texture** target) {
	*target = index == 0 ? m_target : nullptr;
	if (*target)
		(*target)->AddRef();
}

void device::Clear(DWORD, const D3DRECT*, DWORD flags, D3DCOLOR color, float, DWORD) {
	if (!(flags & D3DCLEAR_TARGET) || !m_target || !m_target->target())
		return;
	const float rgba[4] = {((color >> 16) & 0xFF) / 255.0f, ((color >> 8) & 0xFF) / 255.0f, (color & 0xFF) / 255.0f, ((color >> 24) & 0xFF) / 255.0f};
	m_context->ClearRenderTargetView(m_target->target(), rgba);
}

void device::DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitive_count, const void* vertices, UINT stride) {
	if (!m_target || primitive_count == 0 || primitive_count > max_primitive_count)
		return;
	const auto* in = static_cast<const uint8_t*>(vertices);

	switch (type) {
	case D3DPT_POINTLIST: {
		// Direct3D 11 draws points a pixel wide, so each point becomes a square of the point size
		float half_x = m_point_size / float(m_target->width());
		float half_y = m_point_size / float(m_target->height());
		const float corners[6][2] = {{-1, -1}, {1, -1}, {-1, 1}, {-1, 1}, {1, -1}, {1, 1}};
		m_scratch.resize(size_t(primitive_count) * 6 * stride);
		uint8_t* out = m_scratch.data();
		for (UINT i = 0; i < primitive_count; i++) {
			for (const auto& corner : corners) {
				std::memcpy(out, in + size_t(i) * stride, stride);
				float xy[2];
				std::memcpy(xy, out, sizeof(xy));
				xy[0] += corner[0] * half_x;
				xy[1] += corner[1] * half_y;
				std::memcpy(out, xy, sizeof(xy));
				out += stride;
			}
		}
		draw(m_scratch.data(), primitive_count * 6, stride, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		break;
	}
	case D3DPT_LINELIST:
		draw(in, primitive_count * 2, stride, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
		break;
	case D3DPT_LINESTRIP:
		draw(in, primitive_count + 1, stride, D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
		break;
	case D3DPT_TRIANGLELIST:
		draw(in, primitive_count * 3, stride, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		break;
	case D3DPT_TRIANGLESTRIP:
		draw(in, primitive_count + 2, stride, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
		break;
	case D3DPT_TRIANGLEFAN: {
		// Direct3D 11 has no fans, so each triangle of the fan is listed
		m_scratch.resize(size_t(primitive_count) * 3 * stride);
		uint8_t* out = m_scratch.data();
		for (UINT i = 0; i < primitive_count; i++) {
			for (UINT v : {0u, i + 1, i + 2}) {
				std::memcpy(out, in + size_t(v) * stride, stride);
				out += stride;
			}
		}
		draw(m_scratch.data(), primitive_count * 3, stride, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		break;
	}
	default:
		break;
	}
}

ID3D11SamplerState* device::sampler(const sampler_stage& stage) {
	bool min_linear = stage.min_filter >= D3DTEXF_LINEAR;
	bool mag_linear = stage.mag_filter >= D3DTEXF_LINEAR;
	bool mip_linear = stage.mip_filter >= D3DTEXF_LINEAR;
	bool mipmaps = stage.mip_filter != D3DTEXF_NONE;
	uint64_t key = uint64_t(min_linear) | uint64_t(mag_linear) << 1 | uint64_t(mip_linear) << 2 | uint64_t(mipmaps) << 3 | uint64_t(stage.address_u & 0xFF) << 8 |
		uint64_t(stage.address_v & 0xFF) << 16 | uint64_t(stage.address_w & 0xFF) << 24;
	ComPtr<ID3D11SamplerState>& state = m_sampler_states[key];
	if (state)
		return state.Get();

	// Direct3D 9 and 11 number the address modes alike
	auto address = [](DWORD mode) {
		return mode >= D3DTADDRESS_WRAP && mode <= D3DTADDRESS_MIRRORONCE ? D3D11_TEXTURE_ADDRESS_MODE(mode) : D3D11_TEXTURE_ADDRESS_WRAP;
	};
	D3D11_SAMPLER_DESC desc = {};
	desc.Filter = D3D11_FILTER((min_linear ? 0x10 : 0) | (mag_linear ? 0x4 : 0) | (mip_linear ? 0x1 : 0));
	desc.AddressU = address(stage.address_u);
	desc.AddressV = address(stage.address_v);
	desc.AddressW = address(stage.address_w);
	desc.MaxAnisotropy = 1;
	desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
	desc.MaxLOD = mipmaps ? FLT_MAX : 0;
	if (FAILED(m_device->CreateSamplerState(&desc, &state)))
		state = nullptr;
	return state.Get();
}

ID3D11BlendState* device::blend_state() {
	uint64_t key = uint64_t(m_blend) | uint64_t(m_src_blend & 0xFF) << 8 | uint64_t(m_dest_blend & 0xFF) << 16;
	ComPtr<ID3D11BlendState>& state = m_blend_states[key];
	if (state)
		return state.Get();

	D3D11_BLEND_DESC desc = {};
	D3D11_RENDER_TARGET_BLEND_DESC& target = desc.RenderTarget[0];
	target.BlendEnable = m_blend;
	target.SrcBlend = blend_factor(m_src_blend, false);
	target.DestBlend = blend_factor(m_dest_blend, false);
	target.BlendOp = D3D11_BLEND_OP_ADD;
	target.SrcBlendAlpha = blend_factor(m_src_blend, true);
	target.DestBlendAlpha = blend_factor(m_dest_blend, true);
	target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(m_device->CreateBlendState(&desc, &state)))
		state = nullptr;
	return state.Get();
}

bool device::bind_shaders() {
	bool textured_vertices = ((m_fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) > 0;
	shader* vs = m_vertex_shader ? m_vertex_shader : (textured_vertices ? m_vs_textured : m_vs_color);
	shader* ps = m_pixel_shader ? m_pixel_shader : (m_textures[0] ? m_ps_textured : m_ps_color);
	ID3D11InputLayout* layout = vs->input_layout(m_device.Get(), m_fvf);
	if (!layout || !vs->vertex() || !ps->pixel())
		return false;

	m_context->IASetInputLayout(layout);
	m_context->VSSetShader(vs->vertex(), nullptr, 0);
	m_context->PSSetShader(ps->pixel(), nullptr, 0);
	vs->constants()->apply(m_context.Get(), false);
	ps->constants()->apply(m_context.Get(), true);

	// Each sampler of the shader reads the texture and the sampler state of its stage. The texture
	// drawn into reads as nothing.
	ID3D11ShaderResourceView* views[stage_count] = {};
	ID3D11SamplerState* samplers[D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
	auto bind = [&](UINT stage, UINT sampler_slot) {
		if (stage >= stage_count || sampler_slot >= D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT)
			return;
		texture* t = m_textures[stage];
		views[stage] = t && t != m_target ? t->view() : nullptr;
		samplers[sampler_slot] = sampler(m_samplers[stage]);
	};
	if (m_pixel_shader) {
		for (const constant& c : ps->constants()->constants()) {
			if (c.type == constant::kind::sampler)
				bind(c.stage, c.sampler_slot);
		}
	} else if (m_textures[0]) {
		bind(0, 0);
	}
	m_context->PSSetShaderResources(0, UINT(stage_count), views);
	m_context->PSSetSamplers(0, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT, samplers);
	return true;
}

void device::draw(const void* vertices, UINT vertex_count, UINT stride, D3D11_PRIMITIVE_TOPOLOGY topology) {
	if (!bind_shaders())
		return;

	// The vertices go after the last draw's in the buffer, which starts over when they don't fit
	UINT size = vertex_count * stride;
	D3D11_MAP map = D3D11_MAP_WRITE_NO_OVERWRITE;
	if (size > m_vertices_size) {
		D3D11_BUFFER_DESC desc = {};
		desc.ByteWidth = std::max(size, initial_vertex_buffer_size);
		desc.Usage = D3D11_USAGE_DYNAMIC;
		desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		m_vertices.Reset();
		if (FAILED(m_device->CreateBuffer(&desc, nullptr, &m_vertices))) {
			m_vertices_size = 0;
			return;
		}
		m_vertices_size = desc.ByteWidth;
		m_vertices_used = m_vertices_size;
	}
	UINT offset = (m_vertices_used + stride - 1) / stride * stride;
	if (offset + size > m_vertices_size) {
		offset = 0;
		map = D3D11_MAP_WRITE_DISCARD;
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(m_context->Map(m_vertices.Get(), 0, map, 0, &mapped)))
		return;
	std::memcpy(static_cast<uint8_t*>(mapped.pData) + offset, vertices, size);
	m_context->Unmap(m_vertices.Get(), 0);
	m_vertices_used = offset + size;

	ID3D11Buffer* buffer = m_vertices.Get();
	UINT zero = 0;
	m_context->IASetVertexBuffers(0, 1, &buffer, &stride, &zero);
	m_context->IASetPrimitiveTopology(topology);
	m_context->RSSetState(m_rasterizer.Get());
	m_context->OMSetBlendState(blend_state(), nullptr, 0xFFFFFFFF);
	m_context->OMSetDepthStencilState(nullptr, 0);
	m_context->Draw(vertex_count, offset / stride);
}

}
