#pragma once

#include "audio/audio_output.hpp"

#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace tegu {

// An audio output that plays nothing, for tests. It asks its source for samples at the pace a
// device would and can keep them, so tests can check what would have been heard.
//
// With a buffer, it holds that many seconds of samples as a device does, takes samples that far
// ahead, and keeps what it plays out of the buffer. Pausing keeps what the buffer holds, and
// flushing discards it.
class capture_output final : public audio_output {
public:
	explicit capture_output(format fmt, double buffer_seconds = 0);
	~capture_output() override;

	capture_output(const capture_output&) = delete;
	capture_output& operator=(const capture_output&) = delete;

	void set_source(source src) override;
	void set_paused(bool paused) override;
	void flush() override;
	format playing_format() const override { return m_format; }
	double largest_request() const override;

	// Keeps every sample taken from the source from now until the samples are taken back
	void start_recording();
	std::vector<float> stop_recording();

	// The frames played since the output was made, silence included, which stop while it is paused
	int64_t played_frames() const { return m_played; }

private:
	void thread_main();

	format m_format;
	std::thread m_thread;
	std::mutex m_mutex;
	source m_source;
	bool m_recording = false;
	std::vector<float> m_recorded;
	size_t m_buffer_frames = 0;
	std::deque<float> m_buffer; // samples taken but not yet played
	std::atomic<bool> m_quit = false;
	std::atomic<bool> m_paused = false;
	std::atomic<int64_t> m_played = 0;
};

}
