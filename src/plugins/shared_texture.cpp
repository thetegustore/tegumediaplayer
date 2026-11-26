#include "plugins/shared_texture.hpp"

#include <d3d11_1.h>
#include <dxgi1_2.h>

using Microsoft::WRL::ComPtr;

namespace tegu {

std::unique_ptr<shared_texture> shared_texture::create(ID3D11Device* device, const std::wstring& name, UINT width, UINT height, DXGI_FORMAT format) {
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;

	std::unique_ptr<shared_texture> t(new shared_texture);
	ComPtr<IDXGIResource1> resource;
	if (FAILED(device->CreateTexture2D(&desc, nullptr, &t->m_texture)) || FAILED(t->m_texture.As(&t->m_mutex)) || FAILED(t->m_texture.As(&resource)) ||
		FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, name.c_str(), &t->m_handle)))
		return nullptr;
	return t;
}

std::unique_ptr<shared_texture> shared_texture::open(ID3D11Device* device, const std::wstring& name) {
	ComPtr<ID3D11Device1> device1;
	std::unique_ptr<shared_texture> t(new shared_texture);
	if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device1))) ||
		FAILED(device1->OpenSharedResourceByName(name.c_str(), DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, IID_PPV_ARGS(&t->m_texture))) ||
		FAILED(t->m_texture.As(&t->m_mutex)))
		return nullptr;
	return t;
}

shared_texture::~shared_texture() {
	if (m_handle)
		CloseHandle(m_handle);
}

bool shared_texture::lock(DWORD timeout_ms) {
	// WAIT_ABANDONED and WAIT_TIMEOUT count as success codes
	return m_mutex->AcquireSync(0, timeout_ms) == S_OK;
}

void shared_texture::unlock() {
	m_mutex->ReleaseSync(0);
}

}
