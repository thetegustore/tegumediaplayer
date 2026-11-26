#pragma once

#include "dx9on11/constant_table.hpp"
#include "dx9on11/ref_counted.hpp"

#include <map>
#include <string>
#include <vector>

#include <d3d11.h>
#include <d3dcommon.h>
#include <wrl/client.h>

namespace dx9on11 {

// The code HLSL compiled to, or the compiler's messages when it didn't compile
struct compiled_code {
	Microsoft::WRL::ComPtr<ID3DBlob> code; // null when it didn't compile
	std::string error;
};

// A vertex or pixel shader with its constant table
class shader : public ref_counted {
public:
	// Compiles HLSL written for Direct3D 9 with the entry point, for shader model 4. It needs no device,
	// so any thread may compile.
	static compiled_code compile_code(const std::string& text, const char* entry, bool pixel_stage);

	// The shader of the compiled code. Returns null and sets the reason when the code didn't compile or
	// the device can't make the shader.
	static shader* create(ID3D11Device* device, const compiled_code& compiled, bool pixel_stage, std::string& error);

	// compile_code() and create() together
	static shader* compile(ID3D11Device* device, const std::string& text, const char* entry, bool pixel_stage, std::string& error);

	// A shader from compiled code
	static shader* create(ID3D11Device* device, const void* code, size_t size, bool pixel_stage);

	bool pixel_stage() const { return m_pixel != nullptr; }
	ID3D11VertexShader* vertex() const { return m_vertex.Get(); }
	ID3D11PixelShader* pixel() const { return m_pixel.Get(); }

	// Owned by the shader. AddRef it to keep it longer.
	constant_table* constants() const { return m_constants; }

	// For a vertex shader, the input layout of the vertex format, an FVF code the device knows. Null
	// when the vertices don't have what the shader reads.
	ID3D11InputLayout* input_layout(ID3D11Device* device, unsigned long fvf);

private:
	shader() = default;
	~shader() override;

	Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vertex;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> m_pixel;
	constant_table* m_constants = nullptr;
	std::vector<uint8_t> m_code; // a vertex shader's, which input layouts are checked against
	std::map<unsigned long, Microsoft::WRL::ComPtr<ID3D11InputLayout>> m_layouts;
};

}
