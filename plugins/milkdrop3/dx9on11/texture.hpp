#pragma once

#include "dx9on11/ref_counted.hpp"

#include <cstdint>

#include <d3d11.h>
#include <wrl/client.h>

namespace dx9on11 {

// A 2D or volume texture that shaders read, and that a 2D texture made as a target can also be drawn
// into. Pixels given to the functions that make one are 32-bit BGRA, top row first, and for a volume
// texture front slice first. The functions return null when the device can't make the texture.
class texture : public ref_counted {
public:
	// A texture to draw into and read back, without mipmaps
	static texture* create_target(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT format);

	// A texture of the pixels, with a full chain of mipmaps when mipmaps is true
	static texture* create_2d(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height, const uint32_t* pixels, bool mipmaps);
	static texture* create_3d(ID3D11Device* device, UINT width, UINT height, UINT depth, const uint32_t* pixels);

	// A texture someone else made, which binds as a render target, to draw into
	static texture* wrap_target(ID3D11Device* device, ID3D11Texture2D* target);

	// Gives a texture made with create_target() a new size, cleared to black, keeping its format.
	// Whatever refers to the texture keeps referring to it. Returns false and keeps the old size when
	// the device can't make it.
	bool resize_target(ID3D11Device* device, UINT width, UINT height);

	UINT width() const { return m_width; }
	UINT height() const { return m_height; }
	UINT depth() const { return m_depth; } // 1 for a 2D texture

	ID3D11ShaderResourceView* view() const { return m_view.Get(); }
	ID3D11RenderTargetView* target() const { return m_target.Get(); } // null for one that isn't a target

private:
	texture() = default;

	Microsoft::WRL::ComPtr<ID3D11Resource> m_resource;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_view;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_target;
	UINT m_width = 0;
	UINT m_height = 0;
	UINT m_depth = 1;
	DXGI_FORMAT m_format = DXGI_FORMAT_UNKNOWN; // of a texture made with create_target()
};

}
