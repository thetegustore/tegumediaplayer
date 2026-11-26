#include "video/d3d11_device.hpp"

#include <dxgi1_4.h>

#include <iterator>

using Microsoft::WRL::ComPtr;

namespace tegu {

bool create_video_device(IDXGIAdapter* adapter, ComPtr<ID3D11Device>& device, ComPtr<ID3D11DeviceContext>& context) {
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
	D3D_DRIVER_TYPE type = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
	UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
	HRESULT hr = D3D11CreateDevice(adapter, type, nullptr, flags, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, &device, nullptr, &context);
	if (FAILED(hr)) {
		// This adapter can't decode video, so decoders fall back to software
		flags &= ~D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
		hr = D3D11CreateDevice(adapter, type, nullptr, flags, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, &device, nullptr, &context);
	}
	return SUCCEEDED(hr);
}

ComPtr<IDXGIAdapter> find_adapter(LUID luid) {
	ComPtr<IDXGIFactory4> factory;
	ComPtr<IDXGIAdapter> adapter;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter))))
		return nullptr;
	return adapter;
}

std::optional<LUID> adapter_luid(ID3D11Device* device) {
	ComPtr<IDXGIDevice> dxgi_device;
	ComPtr<IDXGIAdapter> adapter;
	DXGI_ADAPTER_DESC desc;
	if (!device || FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi_device))) || FAILED(dxgi_device->GetAdapter(&adapter)) || FAILED(adapter->GetDesc(&desc)))
		return std::nullopt;
	return desc.AdapterLuid;
}

}
