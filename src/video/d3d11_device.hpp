#pragma once

#include <optional>

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace tegu {

// Makes a Direct3D 11 device for showing video, with BGRA support, and with video decoding where the
// adapter has it. A null adapter takes the default one. Returns false when no device can be made.
bool create_video_device(IDXGIAdapter* adapter, Microsoft::WRL::ComPtr<ID3D11Device>& device, Microsoft::WRL::ComPtr<ID3D11DeviceContext>& context);

// The adapter with the LUID, or null when the system has none
Microsoft::WRL::ComPtr<IDXGIAdapter> find_adapter(LUID luid);

// The LUID of the adapter the device runs on
std::optional<LUID> adapter_luid(ID3D11Device* device);

}
