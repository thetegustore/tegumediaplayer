#pragma once

#include <memory>
#include <string>

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace tegu {

// A texture that devices in two processes share by name, on the same graphics card. A keyed mutex
// guards it, so the GPU work one device queued on it finishes before the other device's work on it
// starts. Both sides lock it with key 0.
class shared_texture {
public:
	// Makes the texture under the name, binding as a render target and a shader resource unless the
	// flags say otherwise. Returns null when it can't be made.
	static std::unique_ptr<shared_texture> create(ID3D11Device* device, const std::wstring& name, UINT width, UINT height, DXGI_FORMAT format,
		UINT bind_flags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);

	// Opens a texture another process made, while that process keeps it. Returns null when there is
	// none under the name.
	static std::unique_ptr<shared_texture> open(ID3D11Device* device, const std::wstring& name);

	~shared_texture();

	shared_texture(const shared_texture&) = delete;
	shared_texture& operator=(const shared_texture&) = delete;

	ID3D11Texture2D* texture() const { return m_texture.Get(); }

	// Waits up to the time for the texture. Returns false when the time runs out or the other side
	// ended while it held the texture.
	bool lock(DWORD timeout_ms);
	void unlock();

private:
	shared_texture() = default;

	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texture;
	Microsoft::WRL::ComPtr<IDXGIKeyedMutex> m_mutex;
	HANDLE m_handle = nullptr; // keeps the name while the side that made the texture has it
};

}
