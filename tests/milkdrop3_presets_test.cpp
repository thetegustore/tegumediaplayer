// Every preset of the MilkDrop3 plugin's folder, loaded in the plugin's engine on a device this test
// makes, without a window: its expressions and shaders compile, and it draws. Without the folder,
// which tools/fetch_milkdrop3.ps1 fills, there is nothing to check.
//
//   milkdrop3_presets_test <folder that holds MilkDrop3's presets and textures folders>

#include "plugin.h"

#include "support/check.hpp"
#include "support/run.hpp"
#include "util/utf8.hpp"

#include <windows.h>
#include <d3d11.h>
#include <objbase.h>
#include <wrl/client.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace tegu;

namespace {

std::filesystem::path release_folder;

ComPtr<ID3D11Device> make_device() {
	ComPtr<ID3D11Device> device;
	const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
	for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
		if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, &device, nullptr, nullptr)))
			break;
	}
	return device;
}

ComPtr<ID3D11Texture2D> make_target(ID3D11Device* device) {
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = 320;
	desc.Height = 240;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	ComPtr<ID3D11Texture2D> texture;
	device->CreateTexture2D(&desc, nullptr, &texture);
	return texture;
}

void every_preset_compiles_and_draws() {
	std::filesystem::path presets = release_folder / L"presets";
	if (!std::filesystem::is_directory(presets)) {
		std::printf("no presets in %ls, so none are checked\n", presets.c_str());
		return;
	}

	ComPtr<ID3D11Device> device = make_device();
	ComPtr<ID3D11Texture2D> target = device ? make_target(device.Get()) : nullptr;
	CHECK(target);
	if (!target)
		return;

	// Too large for the stack
	auto owner = std::make_unique<CPlugin>();
	CPlugin& engine = *owner;
	g_plugin = &engine;
	std::wstring error;
	CHECK(engine.Open(device.Get(), presets.c_str(), (release_folder / L"textures").c_str(), error));
	std::vector<float> silence(576);
	double time = 0;
	auto render = [&] {
		bool drawn = engine.Render(target.Get(), time, silence.data(), silence.data());
		time += 1.0 / 60;
		return drawn;
	};
	CHECK(render());

	int count = 0;
	int failed = 0;
	for (const auto& entry : std::filesystem::directory_iterator(presets)) {
		if (entry.path().extension() != L".milk")
			continue;
		count++;
		engine.ClearErrors();
		// The preset's shaders compile on other threads, and the preset plays once they are done
		engine.LoadPreset(entry.path().c_str(), 0.0f);
		engine.LoadPresetTick(true);
		CHECK(entry.path() == engine.m_szCurrentPresetFile);
		bool drawn = render() && render();
		bool warp_fell_back = engine.m_pState->m_nWarpPSVersion > 0 && engine.m_shaders.warp.ptr == engine.m_fallbackShaders_ps.warp.ptr;
		bool comp_fell_back = engine.m_pState->m_nCompPSVersion > 0 && engine.m_shaders.comp.ptr == engine.m_fallbackShaders_ps.comp.ptr;
		if (!drawn || warp_fell_back || comp_fell_back || !engine.m_errors.empty()) {
			failed++;
			std::fprintf(stderr, "%ls:\n", entry.path().filename().c_str());
			for (const ErrorMsg& message : engine.m_errors)
				std::fprintf(stderr, "  %s\n", to_utf8(message.msg).c_str());
		}
	}
	std::printf("%d of %d presets compile and draw\n", count - failed, count);
	CHECK(count > 0);
	CHECK(failed == 0);
	g_plugin = nullptr;
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: milkdrop3_presets_test <folder that holds MilkDrop3's presets and textures folders>\n");
		return 2;
	}
	release_folder = argv[1];
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	static const test::test_case tests[] = {
		{"every_preset_compiles_and_draws", every_preset_compiles_and_draws},
	};
	int result = test::run_tests(tests);
	if (SUCCEEDED(com))
		CoUninitialize();
	return result;
}
