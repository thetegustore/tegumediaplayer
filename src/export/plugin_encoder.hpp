#pragma once

#include "export/export_format.hpp"
#include "export/pcm_source.hpp"
#include "plugins/plugin_process.hpp"
#include "plugins/shared_ring.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

namespace tegu {

// What an encoder writes: the format and quality, the samples it gets, the file, and what the file
// keeps of its source
struct encode_request {
	size_t quality = 0;
	int sample_rate = 0;
	speaker_layout speakers; // of each channel of the samples
	std::filesystem::path path;
	export_metadata metadata;
};

// An export a plugin's encoder writes in the plugin's own process, which reads the samples from a
// ring the player fills. The process ends with the encoder.
class plugin_encoder {
public:
	~plugin_encoder();

	// Starts the plugin's process and opens the encoder. Returns null with the reason in the error
	// when the process doesn't start or the encoder doesn't open.
	static std::unique_ptr<plugin_encoder> open(const export_format& format, const encode_request& request, std::string& error);

	plugin_encoder(const plugin_encoder&) = delete;
	plugin_encoder& operator=(const plugin_encoder&) = delete;

	// Gives the encoder interleaved samples of the request's channels, waiting while the ring is full.
	// Returns false when the encoder failed, its process ended or stopped responding, or the cancel
	// flag turned on, with the reason in error() but for the cancel.
	bool write(const float* samples, size_t frames, const std::atomic<bool>& cancel);

	// Ends the audio and waits for the encoder to finish the file. Returns false as write() does.
	bool finish(const std::atomic<bool>& cancel);

	const std::string& error() const { return m_error; }

private:
	plugin_encoder(const export_format& format);

	bool start(const export_format& format, const encode_request& request);

	// Waits for a free slot of the ring. Returns null when the export can't go on.
	void* free_slot(const std::atomic<bool>& cancel);

	// Whether the process still works, with what it replied. Sets the error when it doesn't.
	bool still_working();
	void take_reply(const plugin_process::reply& reply);

	std::string m_name;
	plugin_process m_process;
	std::unique_ptr<shared_ring> m_ring;
	int m_channels = 0;
	bool m_failed = false;
	bool m_done = false;
	std::string m_error;
};

}
