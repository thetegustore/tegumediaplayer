// A visualizer for the tests. It fills each picture with one color: red is 255 while the audio it
// hears isn't silent and 0 while it is, green is the Green setting, and blue counts its clock up by
// 50 a second, wrapping at 256. The Mode setting makes it fail instead:
//   Draw          draws as above
//   Refuse        refuses to open with a reason
//   Crash         crashes while it draws
//   Hang          stops responding while it draws
//   Stop          reports an error from its second picture on

#include <tegu/plugin.h>

#include "support/test_delays.hpp"

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cmath>

namespace {

enum mode { draw, refuse, crash, hang, stop };

struct test_settings {
	float green;
	int mode;
};

struct test_visualizer {
	const test_settings* settings = nullptr;
	Microsoft::WRL::ComPtr<ID3D11Device> device;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
	int pictures = 0;
};

void* open(const tegu::host* host) {
	const auto* settings = static_cast<const test_settings*>(host->settings());
	if (settings->mode == refuse) {
		host->error("the test visualizer refuses");
		return nullptr;
	}
	auto* v = new test_visualizer;
	v->settings = settings;
	v->device = static_cast<ID3D11Device*>(host->d3d11_device());
	v->device->GetImmediateContext(&v->context);
	return v;
}

void close(void* visualizer) {
	delete static_cast<test_visualizer*>(visualizer);
}

int render(void* visualizer, const tegu_visualizer_frame* frame) {
	tegu::test::pause_now_and_then();
	auto* v = static_cast<test_visualizer*>(visualizer);
	v->pictures++;
	switch (v->settings->mode) {
	case crash:
		*static_cast<volatile int*>(nullptr) = 0;
		break;
	case hang:
		Sleep(INFINITE);
		break;
	case stop:
		if (v->pictures > 1)
			return TEGU_RESULT_ERROR;
		break;
	default:
		break;
	}

	bool loud = false;
	for (uint32_t i = 0; i < frame->frames * 2; i++)
		loud = loud || std::fabs(frame->samples[i]) > 0.01f;
	float color[4] = {loud ? 1.0f : 0.0f, v->settings->green / 255, float(int(frame->time * 50) % 256) / 255, 1};

	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
	if (FAILED(v->device->CreateRenderTargetView(static_cast<ID3D11Resource*>(frame->texture), nullptr, &target)))
		return TEGU_RESULT_ERROR;
	v->context->ClearRenderTargetView(target.Get(), color);
	return TEGU_RESULT_OK;
}

const tegu_visualizer* get_visualizer() {
	static const tegu_visualizer visualizer = {open, close, render, nullptr};
	return &visualizer;
}

}

TEGU_DEFINE_PLUGIN("Tegu test visualizer", "1.0")
TEGU_VISUALIZER(get_visualizer)

TEGU_DEFINE_SETTINGS(test_settings,
	TEGU_NUMBER(green, "Green", 0.0f, 255.0f, 1.0f, 128.0f),
	TEGU_CHOICE(mode, "Mode", "Draw|Refuse|Crash|Hang|Stop", 0))
