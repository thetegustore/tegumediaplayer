#pragma once

#include "audio/audio_output.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

struct IMMDevice;

namespace tegu {

// Plays audio through WASAPI on the chosen device, or on the default device, in the mode chosen.
// When the device in use changes or disappears, the output reopens on the device it should now use.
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
	void set_mode(output_mode mode) override;
	void set_source_format(const format& fmt) override;
	format playing_format() const override;
	device_detail playing_detail() const override;
	double largest_request() const override;

private:
	class device_notifier;

	void thread_main();
	void request(std::atomic<bool>& flag);
	std::wstring device_id();
	void set_playing(const format& fmt, const device_detail& detail, double largest_request);

	// Has the source fill the frames, or fills them with silence without a source
	void fill(float* out, uint32_t frames, const format& fmt, double delay);

	// Plays through the device's spatial sound until the output reopens or quits. Returns false
	// without playing when the device has no spatial sound turned on.
	bool play_spatial(IMMDevice* device, HANDLE buffer_event);

	mutable std::mutex m_device_mutex;
	std::wstring m_device_id; // empty for the default device
	double m_buffer_length = default_buffer_milliseconds / 1000.0; // seconds asked of the device
	output_mode m_mode = output_mode::shared;
	format m_source_format; // which exclusive mode asks the device for first

	// Of the device the output thread has open. The output asks for its whole buffer at most, which
	// the player reads for each audio frame a source queues.
	format m_playing_format;
	device_detail m_playing_detail;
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
