#pragma once

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>
#include <d3d11.h>
#include <d3d9types.h>
#include <wrl/client.h>

namespace dx9on11 {

class shader;
class texture;

// Carries out the Direct3D 9 calls of MilkDrop's renderer on a Direct3D 11 device. The functions keep
// Direct3D 9's names and arguments, so the renderer's code reads as it was written.
//
// Drawing without a vertex shader or without a pixel shader takes the place of the fixed-function
// pipeline, as fixed_function.hlsl describes. Of the render states, only alpha blending and the point
// size take effect. MilkDrop sets the others to values that match how the device draws anyway, with
// no depth test, no culling and solid fill. Texture stage states have no effect for the same reason.
// All calls come from one thread.
class device {
public:
	// Prepares to draw on the device. Returns null and sets the reason when it can't.
	static std::unique_ptr<device> create(ID3D11Device* d3d11, std::string& error);
	~device();

	device(const device&) = delete;
	device& operator=(const device&) = delete;

	ID3D11Device* d3d11() const { return m_device.Get(); }
	ID3D11DeviceContext* context() const { return m_context.Get(); }

	void SetRenderState(D3DRENDERSTATETYPE state, DWORD value);
	void SetSamplerState(DWORD stage, D3DSAMPLERSTATETYPE type, DWORD value);
	void SetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE, DWORD) {}
	void SetTexture(DWORD stage, texture* t);
	void SetVertexShader(shader* s);
	void SetPixelShader(shader* s);
	void SetFVF(DWORD fvf);

	// The target holds an owner of the texture while it is set. GetRenderTarget adds an owner for the
	// caller, as Direct3D 9 does.
	void SetRenderTarget(DWORD index, texture* target);
	void GetRenderTarget(DWORD index, texture** target);

	// Clears the render target to the color. Only D3DCLEAR_TARGET applies.
	void Clear(DWORD count, const D3DRECT* rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil);

	void DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitive_count, const void* vertices, UINT stride);

	// The most primitives one draw takes
	static constexpr UINT max_primitive_count = 65535;

private:
	device() = default;

	struct sampler_stage {
		DWORD min_filter = D3DTEXF_POINT;
		DWORD mag_filter = D3DTEXF_POINT;
		DWORD mip_filter = D3DTEXF_NONE;
		DWORD address_u = D3DTADDRESS_WRAP;
		DWORD address_v = D3DTADDRESS_WRAP;
		DWORD address_w = D3DTADDRESS_WRAP;
	};

	ID3D11SamplerState* sampler(const sampler_stage& stage);
	ID3D11BlendState* blend_state();
	bool bind_shaders();
	void draw(const void* vertices, UINT vertex_count, UINT stride, D3D11_PRIMITIVE_TOPOLOGY topology);

	Microsoft::WRL::ComPtr<ID3D11Device> m_device;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
	Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_vertices;
	UINT m_vertices_size = 0;
	UINT m_vertices_used = 0;
	std::vector<uint8_t> m_scratch; // vertices made from fans and points

	// The fixed-function pipeline's shaders
	shader* m_vs_color = nullptr;
	shader* m_vs_textured = nullptr;
	shader* m_ps_color = nullptr;
	shader* m_ps_textured = nullptr;

	// State set by the calls, as Direct3D 9 keeps it
	static constexpr size_t stage_count = 16;
	std::array<texture*, stage_count> m_textures = {}; // each holds an owner
	std::array<sampler_stage, stage_count> m_samplers = {};
	shader* m_vertex_shader = nullptr; // holds an owner
	shader* m_pixel_shader = nullptr;  // holds an owner
	DWORD m_fvf = 0;
	texture* m_target = nullptr; // holds an owner
	bool m_blend = false;
	DWORD m_src_blend = D3DBLEND_ONE;
	DWORD m_dest_blend = D3DBLEND_ZERO;
	float m_point_size = 1;

	std::map<uint64_t, Microsoft::WRL::ComPtr<ID3D11SamplerState>> m_sampler_states;
	std::map<uint64_t, Microsoft::WRL::ComPtr<ID3D11BlendState>> m_blend_states;
};

}
