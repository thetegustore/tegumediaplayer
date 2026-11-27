#include "player/audio_frame_merger.hpp"

#include <cmath>

namespace tegu {

audio_frame_merger::audio_frame_merger(frame_queue<audio_frame>& queue, std::function<double()> min_seconds)
	: m_queue(queue), m_min_seconds(std::move(min_seconds)) {}

bool audio_frame_merger::put(audio_frame& frame, int serial, double pts) {
	bool taken = merge(frame, serial, pts);
	frame.clear(); // already empty when the queue took it
	return taken;
}

bool audio_frame_merger::merge(audio_frame& frame, int serial, double pts) {
	int frames = frame.frames();
	if (frames <= 0 || frame.sample_rate <= 0)
		return true;

	// Held samples that the frame can't follow, or that it would make longer than their room
	if (m_held.frames() > 0 && serial != m_serial)
		m_held.clear();
	bool same_format = frame.sample_rate == m_held.sample_rate && frame.channels == m_held.channels;
	if ((!same_format || frames >= m_min_frames) && !flush())
		return false;

	// A frame long enough by itself goes in as it is
	double duration = double(frames) / frame.sample_rate;
	if (m_held.frames() == 0) {
		m_min_frames = int(std::ceil(m_min_seconds() * frame.sample_rate));
		if (frames >= m_min_frames)
			return m_queue.put(frame, serial, pts, duration);
	}

	// A shorter one starts the held samples or joins them
	if (m_held.frames() == 0) {
		m_held.sample_rate = frame.sample_rate;
		m_held.channels = frame.channels;
		m_held.samples.reserve(size_t(2 * m_min_frames) * size_t(frame.channels));
		m_serial = serial;
		m_pts = pts;
	}
	m_held.samples.insert(m_held.samples.end(), frame.samples.begin(), frame.samples.end());
	return m_held.frames() < m_min_frames || flush();
}

bool audio_frame_merger::flush() {
	int frames = m_held.frames();
	if (frames == 0)
		return true;
	double duration = double(frames) / m_held.sample_rate;
	bool taken = m_queue.put(m_held, m_serial, m_pts, duration);
	m_held.clear(); // already empty when the queue took it
	return taken;
}

}
