// The MilkDrop3 visualizer, which plays MilkDrop presets to the audio the player plays

#include "plugin.h"

#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <objbase.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace {

// MilkDrop's waveform takes this many samples of each channel a frame
constexpr uint32_t wave_samples = 576;

// What the user sets in the options window
struct settings {
	const char* presets; // a folder, or empty for the presets that come with the plugin
	float preset_seconds;
	float blend_seconds;
	bool beat_cuts;
	bool shuffle;
};

struct visualizer {
	CPlugin* engine = nullptr;
	const settings* user = nullptr;
	bool com = false; // whether open initialized COM, which reads the presets' pictures
	std::vector<float> left = std::vector<float>(wave_samples);
	std::vector<float> right = std::vector<float>(wave_samples);
};

// The folder that holds the plugin's own presets and textures, next to the DLL
std::filesystem::path bundled_folder() {
	HMODULE module = nullptr;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&bundled_folder), &module);
	std::wstring path(MAX_PATH, L'\0');
	DWORD length = GetModuleFileNameW(module, path.data(), DWORD(path.size()));
	path.resize(length);
	return std::filesystem::path(path).parent_path() / L"milkdrop3";
}

std::wstring presets_folder(const settings& user) {
	if (user.presets && user.presets[0])
		return tegu::from_utf8(user.presets);
	return (bundled_folder() / L"presets").wstring();
}

void apply_settings(visualizer& v) {
	CPlugin& engine = *v.engine;
	const settings& user = *v.user;
	if (engine.m_fTimeBetweenPresets != user.preset_seconds)
		engine.m_fNextPresetTime = -1.0f; // picks the time of the next preset again
	engine.m_fTimeBetweenPresets = std::max(user.preset_seconds, 0.1f);
	engine.m_fBlendTimeAuto = std::max(user.blend_seconds, 0.0f);
	engine.m_bHardCutsDisabled = !user.beat_cuts;
	engine.m_bSequentialPresetOrder = !user.shuffle;
	engine.SetPresetDir(presets_folder(user).c_str());
}

void close(void* handle) {
	auto* v = static_cast<visualizer*>(handle);
	delete v->engine;
	g_plugin = nullptr;
	if (v->com)
		CoUninitialize();
	delete v;
}

void* open(const tegu::host* host) {
	auto fail = [&](const std::string& message) -> void* {
		host->error(message);
		return nullptr;
	};
	if (g_plugin)
		return fail("MilkDrop3 draws one picture at a time");
	if (!host->d3d11_device())
		return fail("MilkDrop3 needs a graphics card");

	auto* v = new visualizer;
	v->user = static_cast<const settings*>(host->settings());
	v->com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
	v->engine = new CPlugin;
	g_plugin = v->engine;

	std::wstring error;
	std::wstring textures = (bundled_folder() / L"textures").wstring();
	if (!v->engine->Open(static_cast<ID3D11Device*>(host->d3d11_device()), presets_folder(*v->user).c_str(), textures.c_str(), error)) {
		close(v);
		return fail(tegu::to_utf8(error));
	}
	apply_settings(*v);
	return v;
}

int render(void* handle, const tegu_visualizer_frame* frame) {
	auto* v = static_cast<visualizer*>(handle);

	// The latest 576 samples of each channel, at the scale of the 8-bit samples MilkDrop was made for.
	// Silence fills in before the first sample.
	uint32_t frames = std::min(frame->frames, wave_samples);
	uint32_t silence = wave_samples - frames;
	const float* samples = frame->samples ? frame->samples + size_t(frame->frames - frames) * 2 : nullptr;
	for (uint32_t i = 0; i < wave_samples; i++) {
		float l = 0, r = 0;
		if (samples && i >= silence) {
			l = samples[size_t(i - silence) * 2];
			r = samples[size_t(i - silence) * 2 + 1];
		}
		v->left[i] = std::clamp(l * 128.0f, -128.0f, 127.0f);
		v->right[i] = std::clamp(r * 128.0f, -128.0f, 127.0f);
	}

	auto* target = static_cast<ID3D11Texture2D*>(frame->texture);
	return v->engine->Render(target, frame->time, v->left.data(), v->right.data()) ? TEGU_RESULT_OK : TEGU_RESULT_ERROR;
}

void settings_changed(void* handle) {
	apply_settings(*static_cast<visualizer*>(handle));
}

const tegu_visualizer* get_visualizer() {
	static const tegu_visualizer functions = {open, close, render, settings_changed};
	return &functions;
}

}

TEGU_DEFINE_PLUGIN("MilkDrop3", "3.0")
TEGU_VISUALIZER(get_visualizer)

TEGU_DEFINE_SETTINGS(settings,
	TEGU_FOLDER(presets, "Presets"),
	TEGU_LABEL("Without a folder, the presets that come with MilkDrop3 play."),
	TEGU_NUMBER(preset_seconds, "Seconds per preset", 1.0f, 600.0f, 1.0f, 16.0f),
	TEGU_NUMBER(blend_seconds, "Blend seconds", 0.0f, 10.0f, 0.1f, 2.7f),
	TEGU_TOGGLE(beat_cuts, "Enable cut on beats", false),
	TEGU_TOGGLE(shuffle, "Enable shuffle", true))
