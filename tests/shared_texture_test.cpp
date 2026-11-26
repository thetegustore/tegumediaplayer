// Sharing a texture by name between two devices, as the plugin process and the player do

#include "plugins/shared_texture.hpp"
#include "video/d3d11_device.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <string>

using namespace tegu;
using Microsoft::WRL::ComPtr;

namespace {

struct device {
	ComPtr<ID3D11Device> d3d;
	ComPtr<ID3D11DeviceContext> context;

	device() { create_video_device(nullptr, d3d, context); }
};

// A name no other test run uses
std::wstring unique_name(const wchar_t* object) {
	return L"Local\\TeguMediaPlayer.Test." + std::to_wstring(GetCurrentProcessId()) + L"." + object;
}

// The first pixel of the texture, read back through a staging copy
uint32_t first_pixel(const device& dev, ID3D11Texture2D* texture) {
	D3D11_TEXTURE2D_DESC desc;
	texture->GetDesc(&desc);
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.MiscFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	if (FAILED(dev.d3d->CreateTexture2D(&desc, nullptr, &staging)))
		return 0;
	dev.context->CopyResource(staging.Get(), texture);
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(dev.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return 0;
	uint32_t pixel = *static_cast<const uint32_t*>(mapped.pData);
	dev.context->Unmap(staging.Get(), 0);
	return pixel;
}

void what_one_device_draws_the_other_reads() {
	device maker, reader;
	CHECK(maker.d3d && reader.d3d);
	auto made = shared_texture::create(maker.d3d.Get(), unique_name(L"draw"), 16, 8, DXGI_FORMAT_B8G8R8A8_UNORM);
	auto opened = shared_texture::open(reader.d3d.Get(), unique_name(L"draw"));
	CHECK(made && opened);
	if (!made || !opened)
		return;

	ComPtr<ID3D11RenderTargetView> target;
	CHECK(SUCCEEDED(maker.d3d->CreateRenderTargetView(made->texture(), nullptr, &target)));
	CHECK(made->lock(1000));
	const float color[4] = {1, 0, 0, 1};
	maker.context->ClearRenderTargetView(target.Get(), color);
	made->unlock();

	CHECK(opened->lock(1000));
	CHECK(first_pixel(reader, opened->texture()) == 0xffff0000);
	opened->unlock();
}

void one_side_waits_while_the_other_holds_it() {
	device maker, reader;
	auto made = shared_texture::create(maker.d3d.Get(), unique_name(L"wait"), 4, 4, DXGI_FORMAT_B8G8R8A8_UNORM);
	auto opened = shared_texture::open(reader.d3d.Get(), unique_name(L"wait"));
	CHECK(made && opened);
	if (!made || !opened)
		return;
	CHECK(made->lock(1000));
	CHECK(!opened->lock(50));
	made->unlock();
	CHECK(opened->lock(1000));
	opened->unlock();
}

void a_name_nobody_made_opens_nothing() {
	device reader;
	CHECK(!shared_texture::open(reader.d3d.Get(), unique_name(L"missing")));
}

void the_name_goes_with_the_maker() {
	device maker, reader;
	auto made = shared_texture::create(maker.d3d.Get(), unique_name(L"gone"), 4, 4, DXGI_FORMAT_B8G8R8A8_UNORM);
	CHECK(made != nullptr);
	made.reset();
	CHECK(!shared_texture::open(reader.d3d.Get(), unique_name(L"gone")));
}

}

int main() {
	const test::test_case tests[] = {
		{"what_one_device_draws_the_other_reads", what_one_device_draws_the_other_reads},
		{"one_side_waits_while_the_other_holds_it", one_side_waits_while_the_other_holds_it},
		{"a_name_nobody_made_opens_nothing", a_name_nobody_made_opens_nothing},
		{"the_name_goes_with_the_maker", the_name_goes_with_the_maker},
	};
	return test::run_tests(tests);
}
