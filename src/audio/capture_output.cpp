#include "audio/capture_output.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace tegu {

namespace {

// Samples are taken in periods this long, as a device buffer would empty
constexpr std::chrono::milliseconds period(10);

}

capture_output::capture_output(format fmt, double buffer_seconds) : m_format(fmt) {
	m_buffer_frames = size_t(std::llround(buffer_seconds * fmt.sample_rate));
	m_thread = std::thread([this] { thread_main(); });
}

capture_output::~capture_output() {
	m_quit = true;
	m_thread.join();
}

void capture_output::set_source(source src) {
	std::lock_guard lock(m_mutex);
	m_source = std::move(src);
	m_buffer.clear();
}

void capture_output::set_paused(bool paused) {
	m_paused = paused;
}

void capture_output::flush() {
	std::lock_guard lock(m_mutex);
	m_buffer.clear();
}

double capture_output::largest_request() const {
	return double(m_buffer_frames) / m_format.sample_rate + std::chrono::duration<double>(period).count();
}

void capture_output::start_recording() {
	std::lock_guard lock(m_mutex);
	m_recorded.clear();
	m_recording = true;
}

std::vector<float> capture_output::stop_recording() {
	std::lock_guard lock(m_mutex);
	m_recording = false;
	return std::move(m_recorded);
}

void capture_output::thread_main() {
	size_t channels = size_t(m_format.channels);
	uint32_t frames = uint32_t(m_format.sample_rate * period.count() / 1000);
	std::vector<float> taken;
	auto next = std::chrono::steady_clock::now();

	while (!m_quit) {
		next += period;
		if (!m_paused) {
			std::lock_guard lock(m_mutex);

			// The source fills the buffer to a period past its length, and what it held plays first
			size_t held = m_buffer.size() / channels;
			size_t wanted = m_buffer_frames + frames > held ? m_buffer_frames + frames - held : 0;
			if (m_source && wanted > 0) {
				taken.resize(wanted * channels);
				m_source(taken.data(), uint32_t(wanted), m_format, double(held) / m_format.sample_rate);
				m_buffer.insert(m_buffer.end(), taken.begin(), taken.end());
			}

			// A period plays, with silence once the buffer runs out
			size_t played = std::min(m_buffer.size(), size_t(frames) * channels);
			if (m_recording) {
				m_recorded.insert(m_recorded.end(), m_buffer.begin(), m_buffer.begin() + std::ptrdiff_t(played));
				m_recorded.insert(m_recorded.end(), size_t(frames) * channels - played, 0.0f);
			}
			m_buffer.erase(m_buffer.begin(), m_buffer.begin() + std::ptrdiff_t(played));
			m_played += frames;
		}
		std::this_thread::sleep_until(next);
	}
}

}
