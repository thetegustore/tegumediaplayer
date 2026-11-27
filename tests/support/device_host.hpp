#pragma once

#include "player/media_source.hpp"

#include <d3d11.h>
#include <wrl/client.h>

#include <mutex>

namespace tegu::test {

// Stands in for the player when a test plays a file with a plugin_source, and only hands out the
// device the test chooses
struct device_host final : source_host {
	std::mutex mutex;
	Microsoft::WRL::ComPtr<ID3D11Device> device;

	void set_device(Microsoft::WRL::ComPtr<ID3D11Device> d) {
		std::lock_guard lock(mutex);
		device = std::move(d);
	}

	ID3D11Device* wait_for_device(const session&) override {
		std::lock_guard lock(mutex);
		return device.Get();
	}
	bool hardware_decoding() const override { return true; }
	bool repeat() const override { return false; }
	void audio_started(session&) override {}
	double audio_frame_seconds() const override { return 0; }
	void flush_audio_output() override {}
	void notify() override {}
	void wake_presenter() override {}
	void request_seek(session&, double, seek_mode) override {}
};

}
