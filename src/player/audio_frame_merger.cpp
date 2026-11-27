#include "player/audio_frame_merger.hpp"

#include <cmath>

namespace tegu {

audio_frame_merger::audio_frame_merger(frame_queue& queue, std::function<double()> min_seconds)
	: m_queue(queue), m_min_seconds(std::move(min_seconds)), m_held(av_frame_alloc()) {}

bool audio_frame_merger::put(AVFrame* frame, int serial, double pts) {
	bool taken = merge(frame, serial, pts);
	av_frame_unref(frame); // already empty when the queue took it
	return taken;
}

bool audio_frame_merger::merge(AVFrame* frame, int serial, double pts) {
	if (frame->nb_samples <= 0)
		return true;

	// Held samples that the frame can't follow, or that it would make longer than their room
	if (m_count > 0 && serial != m_serial) {
		av_frame_unref(m_held.get());
		m_count = 0;
	}
	bool same_format = frame->format == m_held->format && frame->sample_rate == m_held->sample_rate && av_channel_layout_compare(&frame->ch_layout, &m_held->ch_layout) == 0;
	if ((!same_format || frame->nb_samples >= m_min_samples) && !flush())
		return false;

	// A frame long enough by itself goes in as it is
	double duration = frame->sample_rate > 0 ? double(frame->nb_samples) / frame->sample_rate : 0;
	if (m_count == 0) {
		m_min_samples = int(std::ceil(m_min_seconds() * frame->sample_rate));
		if (frame->nb_samples >= m_min_samples)
			return m_queue.put(frame, serial, pts, duration);
	}

	// A shorter one starts the held samples or joins them. Room for twice the length holds a frame
	// shorter than it after held samples shorter than it.
	if (m_count == 0) {
		m_held->format = frame->format;
		m_held->sample_rate = frame->sample_rate;
		av_channel_layout_copy(&m_held->ch_layout, &frame->ch_layout);
		m_held->nb_samples = 2 * m_min_samples;
		if (av_frame_get_buffer(m_held.get(), 0) < 0) {
			av_frame_unref(m_held.get());
			return m_queue.put(frame, serial, pts, duration);
		}
		m_serial = serial;
		m_pts = pts;
	}
	av_samples_copy(m_held->extended_data, frame->extended_data, m_count, 0, frame->nb_samples, frame->ch_layout.nb_channels, AVSampleFormat(frame->format));
	m_count += frame->nb_samples;
	return m_count < m_min_samples || flush();
}

bool audio_frame_merger::flush() {
	if (m_count == 0)
		return true;
	m_held->nb_samples = m_count;
	double duration = double(m_count) / m_held->sample_rate;
	m_count = 0;
	bool taken = m_queue.put(m_held.get(), m_serial, m_pts, duration);
	av_frame_unref(m_held.get()); // already empty when the queue took it
	return taken;
}

}
