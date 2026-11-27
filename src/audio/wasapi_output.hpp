#pragma once

#include "audio/audio_output.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

namespace tegu {

// Plays audio through shared-mode WASAPI on the chosen device, or on the default device. When the
// device in use changes or disappears, the output reopens on the device it should now use.
class wasapi_output final : public audio_output {
public:
	wasapi_output();
	~wasapi_output() override;

	wasapi_output(const wasapi_output&) = delete;
	wasapi_output& operator=(const wasapi_output&) = delete;

	void set_source(source src) override;
	void set_paused(bool paused) override;
	void flush() override;
	void set_device(const std::wstring& id) override;
	void set_buffer_length(double seconds) override;
	format playing_format() const override;
	double largest_request() const override;

private:
	class device_notifier;

	void thread_main();
	void request(std::atomic<bool>& flag);
	std::wstring device_id();
	double buffer_length();
	void set_playing(const format& fmt, double largest_request);

	mutable std::mutex m_device_mutex;
	std::wstring m_device_id; // empty for the default device
	double m_buffer_length = default_buffer_milliseconds / 1000.0; // seconds asked of the device

	// Of the device the output thread has open. The output asks for its whole buffer at most, which
	// the player reads for each audio frame a source queues.
	format m_playing_format;
	std::atomic<double> m_largest_request = 0;

	std::thread m_thread;
	HANDLE m_wake = nullptr;

	std::mutex m_source_mutex;
	source m_source;
	std::atomic<bool> m_has_source = false;

	std::atomic<bool> m_quit = false;
	std::atomic<bool> m_paused = false;
	std::atomic<bool> m_flush = false;
	std::atomic<bool> m_reopen = false;
};

}
