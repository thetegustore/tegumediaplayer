#include "dx9on11/texture.hpp"

using Microsoft::WRL::ComPtr;

namespace dx9on11 {

texture* texture::create_target(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT format) {
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

	ComPtr<ID3D11Texture2D> resource;
	auto* t = new texture;
	if (FAILED(device->CreateTexture2D(&desc, nullptr, &resource)) || FAILED(device->CreateShaderResourceView(resource.Get(), nullptr, &t->m_view)) ||
		FAILED(device->CreateRenderTargetView(resource.Get(), nullptr, &t->m_target))) {
		t->Release();
		return nullptr;
	}
	t->m_resource = resource;
	t->m_width = width;
	t->m_height = height;
	t->m_format = format;
	return t;
}

bool texture::resize_target(ID3D11Device* device, UINT width, UINT height) {
	texture* replacement = create_target(device, width, height, m_format);
	if (!replacement)
		return false;
	ComPtr<ID3D11DeviceContext> context;
	device->GetImmediateContext(&context);
	const float black[4] = {0, 0, 0, 1};
	context->ClearRenderTargetView(replacement->m_target.Get(), black);
	m_resource.Swap(replacement->m_resource);
	m_view.Swap(replacement->m_view);
	m_target.Swap(replacement->m_target);
	m_width = width;
	m_height = height;
	replacement->Release();
	return true;
}

texture* texture::create_2d(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height, const uint32_t* pixels, bool mipmaps) {
	// The device makes the mipmaps from the full-size picture, which needs a texture it can draw into
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = mipmaps ? 0 : 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mipmaps ? D3D11_BIND_RENDER_TARGET : 0);
	desc.MiscFlags = mipmaps ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;

	ComPtr<ID3D11Texture2D> resource;
	D3D11_SUBRESOURCE_DATA data = {pixels, width * 4, 0};
	auto* t = new texture;
	if (FAILED(device->CreateTexture2D(&desc, mipmaps ? nullptr : &data, &resource)) || FAILED(device->CreateShaderResourceView(resource.Get(), nullptr, &t->m_view))) {
		t->Release();
		return nullptr;
	}
	if (mipmaps) {
		context->UpdateSubresource(resource.Get(), 0, nullptr, pixels, width * 4, 0);
		context->GenerateMips(t->m_view.Get());
	}
	t->m_resource = resource;
	t->m_width = width;
	t->m_height = height;
	return t;
}

texture* texture::create_3d(ID3D11Device* device, UINT width, UINT height, UINT depth, const uint32_t* pixels) {
	D3D11_TEXTURE3D_DESC desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.Depth = depth;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

	ComPtr<ID3D11Texture3D> resource;
	D3D11_SUBRESOURCE_DATA data = {pixels, width * 4, width * height * 4};
	auto* t = new texture;
	if (FAILED(device->CreateTexture3D(&desc, &data, &resource)) || FAILED(device->CreateShaderResourceView(resource.Get(), nullptr, &t->m_view))) {
		t->Release();
		return nullptr;
	}
	t->m_resource = resource;
	t->m_width = width;
	t->m_height = height;
	t->m_depth = depth;
	return t;
}

texture* texture::wrap_target(ID3D11Device* device, ID3D11Texture2D* target) {
	D3D11_TEXTURE2D_DESC desc;
	target->GetDesc(&desc);
	auto* t = new texture;
	if (FAILED(device->CreateRenderTargetView(target, nullptr, &t->m_target))) {
		t->Release();
		return nullptr;
	}
	t->m_resource = target;
	t->m_width = desc.Width;
	t->m_height = desc.Height;
	return t;
}

}
