// The MilkDrop3 visualizer drawing frames into textures of a device this test makes, without a window
// and without sound: pictures that aren't black and change from frame to frame, and a change of size
// between frames. The presets come from MilkDrop3's release when they are there, and else from a small
// preset the test writes.
//
//   milkdrop3_plugin_test <milkdrop3.dll> <folder that holds MilkDrop3's presets folder>

#include "support/check.hpp"
#include "support/plugin_dll.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "util/utf8.hpp"

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace tegu;

namespace {

// A preset whose shaders keep and brighten the last frame and whose wave draws the audio
constexpr char test_preset[] =
	"MILKDROP_PRESET_VERSION=201\r\n"
	"PSVERSION=2\r\n"
	"PSVERSION_WARP=2\r\n"
	"PSVERSION_COMP=2\r\n"
	"[preset00]\r\n"
	"fRating=3.000\r\n"
	"fDecay=0.980\r\n"
	"nWaveMode=0\r\n"
	"fWaveAlpha=1.000\r\n"
	"fWaveScale=2.000\r\n"
	"wave_r=1.000\r\n"
	"wave_g=0.500\r\n"
	"wave_b=0.250\r\n"
	"zoom=1.010\r\n"
	"rot=0.020\r\n"
	"per_frame_1=wave_r = 0.5 + 0.5*sin(time*3);\r\n"
	"warp_1=`shader_body\r\n"
	"warp_2=`{\r\n"
	"warp_3=`    ret = tex2D(sampler_main, uv).xyz * 0.97;\r\n"
	"warp_4=`}\r\n"
	"comp_1=`shader_body\r\n"
	"comp_2=`{\r\n"
	"comp_3=`    ret = GetPixel(uv) + GetBlur1(uv)*0.2;\r\n"
	"comp_4=`}\r\n";

std::filesystem::path plugin_path;
std::filesystem::path release_folder;

struct device {
	ComPtr<ID3D11Device> d3d11;
	ComPtr<ID3D11DeviceContext> context;

	device() {
		const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
		for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
			if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, &d3d11, nullptr, &context)))
				return;
		}
	}
};

// A texture to draw a frame into, as the player gives one, and its pixels read back
struct frame_texture {
	ComPtr<ID3D11Texture2D> target;
	ComPtr<ID3D11Texture2D> staging;
	UINT width;
	UINT height;

	frame_texture(ID3D11Device* d3d11, UINT w, UINT h) : width(w), height(h) {
		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = w;
		desc.Height = h;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		d3d11->CreateTexture2D(&desc, nullptr, &target);
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		d3d11->CreateTexture2D(&desc, nullptr, &staging);
	}

	// The color of each pixel, without alpha
	std::vector<uint32_t> pixels(ID3D11DeviceContext* context) {
		std::vector<uint32_t> result(size_t(width) * height);
		context->CopyResource(staging.Get(), target.Get());
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			return {};
		for (UINT y = 0; y < height; y++) {
			const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch);
			for (UINT x = 0; x < width; x++)
				result[size_t(y) * width + x] = row[x] & 0xFFFFFF;
		}
		context->Unmap(staging.Get(), 0);
		return result;
	}
};

bool any_lit(const std::vector<uint32_t>& pixels) {
	for (uint32_t p : pixels) {
		if ((p & 0xFF) > 8 || ((p >> 8) & 0xFF) > 8 || ((p >> 16) & 0xFF) > 8)
			return true;
	}
	return false;
}

// A visualizer of the plugin, open on the device with the presets
struct fixture {
	test::plugin_dll plugin{plugin_path};
	void* visualizer = nullptr;
	test::temporary_folder folder;
	std::string presets;
	device dev;
	std::vector<float> samples;
	double time = 0;

	fixture() {
		if (!plugin.visualizes() || !dev.d3d11)
			return;

		// The release's presets, or else the test's own
		std::filesystem::path release_presets = release_folder / L"presets";
		if (std::filesystem::is_directory(release_presets)) {
			presets = to_utf8(release_presets.wstring());
		} else {
			test::write_text(folder.path / L"test.milk", test_preset);
			presets = to_utf8(folder.path.wstring());
		}
		plugin.set_settings({{"presets", presets}});
		visualizer = plugin.open_visualizer(dev.d3d11.Get());
		if (!visualizer)
			std::fprintf(stderr, "open failed: %s\n", plugin.error().c_str());
	}

	~fixture() {
		if (visualizer)
			plugin.close_visualizer(visualizer);
	}

	// Draws a frame a 60th of a second after the last one, with a sine tone and noise
	bool render(frame_texture& target) {
		constexpr uint32_t frames = 2048;
		constexpr int rate = 48000;
		samples.resize(size_t(frames) * 2);
		for (uint32_t i = 0; i < frames; i++) {
			double t = time + double(i) / rate;
			float value = float(0.6 * std::sin(2 * 3.14159265358979 * 110 * t) + 0.2 * (double(rand()) / RAND_MAX - 0.5));
			samples[size_t(i) * 2] = value;
			samples[size_t(i) * 2 + 1] = -value;
		}
		tegu_visualizer_frame frame = {target.target.Get(), target.width, target.height, time, samples.data(), frames, rate};
		time += 1.0 / 60;
		return plugin.render(visualizer, frame) == TEGU_RESULT_OK;
	}
};

void draws_pictures_that_change() {
	fixture f;
	CHECK(f.visualizer);
	if (!f.visualizer)
		return;

	frame_texture target(f.dev.d3d11.Get(), 320, 240);
	bool drawn = true;
	for (int i = 0; i < 30; i++)
		drawn = drawn && f.render(target);
	CHECK(drawn);
	std::vector<uint32_t> first = target.pixels(f.dev.context.Get());
	for (int i = 0; i < 30; i++)
		drawn = drawn && f.render(target);
	CHECK(drawn);
	std::vector<uint32_t> second = target.pixels(f.dev.context.Get());

	CHECK(any_lit(first));
	CHECK(any_lit(second));
	CHECK(first != second);
}

void draws_at_a_new_size() {
	fixture f;
	CHECK(f.visualizer);
	if (!f.visualizer)
		return;

	frame_texture first(f.dev.d3d11.Get(), 320, 240);
	for (int i = 0; i < 10; i++)
		CHECK(f.render(first));

	frame_texture resized(f.dev.d3d11.Get(), 200, 150);
	for (int i = 0; i < 30; i++)
		CHECK(f.render(resized));
	CHECK(any_lit(resized.pixels(f.dev.context.Get())));
}

void changes_settings_while_open() {
	fixture f;
	CHECK(f.visualizer);
	if (!f.visualizer)
		return;

	frame_texture target(f.dev.d3d11.Get(), 160, 120);
	CHECK(f.render(target));
	f.plugin.set_settings({{"presets", f.presets}, {"preset_seconds", "1"}, {"beat_cuts", "1"}, {"shuffle", "0"}});
	for (int i = 0; i < 120; i++)
		CHECK(f.render(target));
	CHECK(any_lit(target.pixels(f.dev.context.Get())));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc != 3) {
		std::fprintf(stderr, "usage: milkdrop3_plugin_test <milkdrop3.dll> <folder that holds MilkDrop3's presets folder>\n");
		return 2;
	}
	plugin_path = argv[1];
	release_folder = argv[2];
	static const test::test_case tests[] = {
		{"draws_pictures_that_change", draws_pictures_that_change},
		{"draws_at_a_new_size", draws_at_a_new_size},
		{"changes_settings_while_open", changes_settings_while_open},
	};
	return test::run_tests(tests);
}
