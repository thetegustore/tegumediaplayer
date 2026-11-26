#include "dx9on11/constant_table.hpp"

#include <algorithm>
#include <cstring>

#include <d3d11shader.h>
#include <d3dcompiler.h>

using Microsoft::WRL::ComPtr;

namespace dx9on11 {

constant_table* constant_table::create(ID3D11Device* device, const void* code, size_t size) {
	ComPtr<ID3D11ShaderReflection> reflection;
	D3D11_SHADER_DESC shader_desc;
	if (FAILED(D3DReflect(code, size, IID_PPV_ARGS(&reflection))) || FAILED(reflection->GetDesc(&shader_desc)))
		return nullptr;

	auto* table = new constant_table;
	auto fail = [&] {
		table->Release();
		return nullptr;
	};

	// Shaders written for Direct3D 9 keep their constants as globals, which land in one buffer
	for (UINT b = 0; b < shader_desc.ConstantBuffers; b++) {
		ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByIndex(b);
		D3D11_SHADER_BUFFER_DESC buffer_desc;
		D3D11_SHADER_INPUT_BIND_DESC bind_desc;
		if (FAILED(buffer->GetDesc(&buffer_desc)) || buffer_desc.Type != D3D_CT_CBUFFER || FAILED(reflection->GetResourceBindingDescByName(buffer_desc.Name, &bind_desc)))
			return fail();
		if (table->m_buffer)
			return fail();

		for (UINT v = 0; v < buffer_desc.Variables; v++) {
			ID3D11ShaderReflectionVariable* variable = buffer->GetVariableByIndex(v);
			D3D11_SHADER_VARIABLE_DESC variable_desc;
			D3D11_SHADER_TYPE_DESC type_desc;
			if (FAILED(variable->GetDesc(&variable_desc)) || FAILED(variable->GetType()->GetDesc(&type_desc)))
				return fail();

			// A Direct3D 9 constant table lists only what the shader uses
			if (!(variable_desc.uFlags & D3D_SVF_USED))
				continue;
			constant c;
			c.name = variable_desc.Name;
			c.offset = variable_desc.StartOffset;
			c.size = variable_desc.Size;
			c.rows = type_desc.Rows;
			c.columns = type_desc.Columns;
			if (type_desc.Class == D3D_SVC_MATRIX_COLUMNS)
				c.type = constant::kind::matrix;
			else if (type_desc.Class == D3D_SVC_VECTOR || type_desc.Class == D3D_SVC_SCALAR)
				c.type = constant::kind::vector;
			else
				continue;
			table->m_constants.push_back(c);
		}

		D3D11_BUFFER_DESC desc = {};
		desc.ByteWidth = (buffer_desc.Size + 15) / 16 * 16;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		if (FAILED(device->CreateBuffer(&desc, nullptr, &table->m_buffer)))
			return fail();
		table->m_values.assign(desc.ByteWidth, 0);
		table->m_buffer_slot = bind_desc.BindPoint;
	}

	// A sampler of a Direct3D 9 shader compiles to a texture and a sampler of the same name. A texture
	// without one, as in a shader written for Direct3D 11, reads with the sampler of its own slot.
	for (UINT r = 0; r < shader_desc.BoundResources; r++) {
		D3D11_SHADER_INPUT_BIND_DESC texture_desc;
		if (FAILED(reflection->GetResourceBindingDesc(r, &texture_desc)) || texture_desc.Type != D3D_SIT_TEXTURE)
			continue;
		constant c;
		c.name = texture_desc.Name;
		c.type = constant::kind::sampler;
		c.stage = texture_desc.BindPoint;
		c.sampler_slot = texture_desc.BindPoint;
		for (UINT s = 0; s < shader_desc.BoundResources; s++) {
			D3D11_SHADER_INPUT_BIND_DESC sampler_desc;
			if (SUCCEEDED(reflection->GetResourceBindingDesc(s, &sampler_desc)) && sampler_desc.Type == D3D_SIT_SAMPLER && std::strcmp(sampler_desc.Name, texture_desc.Name) == 0)
				c.sampler_slot = sampler_desc.BindPoint;
		}
		table->m_constants.push_back(c);
	}
	return table;
}

void constant_table::SetVector(const constant* handle, const DirectX::XMFLOAT4& value) {
	if (!handle || handle->type != constant::kind::vector)
		return;
	std::memcpy(m_values.data() + handle->offset, &value, std::min<size_t>(handle->size, sizeof(value)));
	m_changed = true;
}

void constant_table::SetMatrix(const constant* handle, const DirectX::XMMATRIX& value) {
	if (!handle || handle->type != constant::kind::matrix)
		return;

	// A column-major matrix keeps each column in a register of its own
	DirectX::XMFLOAT4X4 m;
	DirectX::XMStoreFloat4x4(&m, value);
	for (UINT column = 0; column < handle->columns && column < 4; column++) {
		float values[4] = {};
		for (UINT row = 0; row < handle->rows && row < 4; row++)
			values[row] = m.m[row][column];
		size_t at = handle->offset + size_t(column) * 16;
		std::memcpy(m_values.data() + at, values, std::min<size_t>(sizeof(values), m_values.size() - at));
	}
	m_changed = true;
}

void constant_table::apply(ID3D11DeviceContext* context, bool pixel_stage) {
	if (!m_buffer)
		return;
	if (m_changed) {
		context->UpdateSubresource(m_buffer.Get(), 0, nullptr, m_values.data(), 0, 0);
		m_changed = false;
	}
	ID3D11Buffer* buffer = m_buffer.Get();
	if (pixel_stage)
		context->PSSetConstantBuffers(m_buffer_slot, 1, &buffer);
	else
		context->VSSetConstantBuffers(m_buffer_slot, 1, &buffer);
}

}
