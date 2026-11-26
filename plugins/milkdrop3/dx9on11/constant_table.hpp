#pragma once

#include "dx9on11/ref_counted.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include <d3d11.h>
#include <DirectXMath.h>
#include <wrl/client.h>

namespace dx9on11 {

// What a shader reads, as the D3DX constant table of a Direct3D 9 shader describes it
struct constant {
	enum class kind { sampler, vector, matrix };

	std::string name;
	kind type = kind::vector;

	// For a sampler, the stage its texture binds at, which is the slot of its texture in the shader.
	// The device binds that stage's sampler state at sampler_slot.
	UINT stage = 0;
	UINT sampler_slot = 0;

	// For a vector or a matrix, where its value goes in the shader's constant buffer
	UINT offset = 0;
	UINT size = 0;
	UINT rows = 0;
	UINT columns = 0;
};

// The constants of one shader, read from its compiled code, with the values the shader gets on its
// next draw. A handle is a constant's address, or null for none.
class constant_table : public ref_counted {
public:
	// Reads the constants a shader uses from its compiled code. Returns null when the code can't be read
	// or the device can't make its constant buffer.
	static constant_table* create(ID3D11Device* device, const void* code, size_t size);

	const std::vector<constant>& constants() const { return m_constants; }

	// Values for a vector, or for a matrix's rows and columns from the top left of the 4x4 matrix
	void SetVector(const constant* handle, const DirectX::XMFLOAT4& value);
	void SetMatrix(const constant* handle, const DirectX::XMMATRIX& value);

	// Uploads the values that changed, and binds the constant buffer for the shader's stage
	void apply(ID3D11DeviceContext* context, bool pixel_stage);

private:
	constant_table() = default;

	std::vector<constant> m_constants;
	std::vector<uint8_t> m_values;
	bool m_changed = true;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_buffer; // null for a shader without constants
	UINT m_buffer_slot = 0;
};

}
