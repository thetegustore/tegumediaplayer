#include "dx9on11/shader.hpp"

#include <windows.h>
#include <d3d9types.h>
#include <d3dcompiler.h>

using Microsoft::WRL::ComPtr;

namespace dx9on11 {

compiled_code shader::compile_code(const std::string& text, const char* entry, bool pixel_stage) {
	// Shader model 3 and earlier ran doubles as floats, which shader model 4 only does when told
	const D3D_SHADER_MACRO defines[] = {{"double", "float"}, {"double2", "float2"}, {"double3", "float3"}, {"double4", "float4"}, {nullptr, nullptr}};
	compiled_code compiled;
	ComPtr<ID3DBlob> messages;
	HRESULT hr = D3DCompile(text.data(), text.size(), nullptr, defines, nullptr, entry, pixel_stage ? "ps_4_0" : "vs_4_0", D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &compiled.code,
		&messages);
	if (FAILED(hr)) {
		compiled.code = nullptr;
		compiled.error = messages ? std::string(static_cast<const char*>(messages->GetBufferPointer()), messages->GetBufferSize()) : "the shader doesn't compile";
	}
	return compiled;
}

shader* shader::create(ID3D11Device* device, const compiled_code& compiled, bool pixel_stage, std::string& error) {
	if (!compiled.code) {
		error = compiled.error;
		return nullptr;
	}
	shader* s = create(device, compiled.code->GetBufferPointer(), compiled.code->GetBufferSize(), pixel_stage);
	if (!s)
		error = "the device can't make the shader";
	return s;
}

shader* shader::compile(ID3D11Device* device, const std::string& text, const char* entry, bool pixel_stage, std::string& error) {
	return create(device, compile_code(text, entry, pixel_stage), pixel_stage, error);
}

shader* shader::create(ID3D11Device* device, const void* code, size_t size, bool pixel_stage) {
	auto* s = new shader;
	s->m_constants = constant_table::create(device, code, size);
	HRESULT hr = pixel_stage ? device->CreatePixelShader(code, size, nullptr, &s->m_pixel) : device->CreateVertexShader(code, size, nullptr, &s->m_vertex);
	if (!s->m_constants || FAILED(hr)) {
		s->Release();
		return nullptr;
	}
	if (!pixel_stage)
		s->m_code.assign(static_cast<const uint8_t*>(code), static_cast<const uint8_t*>(code) + size);
	return s;
}

shader::~shader() {
	if (m_constants)
		m_constants->Release();
}

ID3D11InputLayout* shader::input_layout(ID3D11Device* device, unsigned long fvf) {
	auto found = m_layouts.find(fvf);
	if (found != m_layouts.end())
		return found->second.Get();

	// Positions and colors come first in every vertex format MilkDrop draws with. Colors are D3DCOLOR
	// values, which vertex shaders read as RGBA and swizzle.
	D3D11_INPUT_ELEMENT_DESC elements[4] = {
		{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
		{"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
	};
	UINT count = 2;
	switch ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) {
	case 0:
		break;
	case 1:
		elements[count++] = {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0};
		break;
	default:
		// MilkDrop's mesh vertex: warped and original texture coordinates, then radius and angle
		elements[count++] = {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0};
		elements[count++] = {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0};
		break;
	}

	ComPtr<ID3D11InputLayout> layout;
	if (m_code.empty() || FAILED(device->CreateInputLayout(elements, count, m_code.data(), m_code.size(), &layout)))
		layout = nullptr;
	m_layouts[fvf] = layout;
	return layout.Get();
}

}
