#include "ffmpeg/packet_decoder.hpp"

namespace tegu::ffmpeg_plugin {

void packet_decoder::put(AVPacket* packet) {
	av::packet_ptr copy(av_packet_alloc());
	av_packet_move_ref(copy.get(), packet);
	std::lock_guard lock(m_mutex);
	m_waiting.push_back({std::move(copy), mark::packet});
}

void packet_decoder::put_restart() {
	std::lock_guard lock(m_mutex);
	m_waiting.push_back({nullptr, mark::restart});
}

void packet_decoder::put_end() {
	std::lock_guard lock(m_mutex);
	m_waiting.push_back({nullptr, mark::end});
}

void packet_decoder::flush() {
	{
		std::lock_guard lock(m_mutex);
		m_waiting.clear();
	}
	avcodec_flush_buffers(m_context.get());
	m_draining = false;
	m_restarts = false;
	m_ended = false;
}

void packet_decoder::replace(av::codec_context_ptr context) {
	m_context = std::move(context);
	m_draining = false;
	m_restarts = false;
	m_ended = false;
}

size_t packet_decoder::waiting() const {
	std::lock_guard lock(m_mutex);
	return m_waiting.size();
}

bool packet_decoder::take(entry& next) {
	std::lock_guard lock(m_mutex);
	if (m_waiting.empty())
		return false;
	next = std::move(m_waiting.front());
	m_waiting.pop_front();
	return true;
}

// Follows the send and receive loop of FFmpeg's decoding API
packet_decoder::result packet_decoder::receive(AVFrame* frame) {
	AVCodecContext* ctx = m_context.get();
	for (;;) {
		if (m_ended)
			return result::end;
		int ret = avcodec_receive_frame(ctx, frame);
		if (ret >= 0)
			return result::frame;

		// A drained decoder starts over, or the stream ends. A decoder that asks for input while it
		// drains has nothing more to give either.
		if (ret == AVERROR_EOF || (m_draining && ret == AVERROR(EAGAIN))) {
			avcodec_flush_buffers(ctx);
			m_draining = false;
			if (m_restarts) {
				m_restarts = false;
				continue;
			}
			m_ended = true;
			return result::end;
		}

		// Other errors are damaged data, and decoding goes on with the next packet
		if (m_draining)
			continue;
		entry next;
		if (!take(next))
			return result::needs_packet;
		if (next.kind != mark::packet) {
			avcodec_send_packet(ctx, nullptr);
			m_draining = true;
			m_restarts = next.kind == mark::restart;
			continue;
		}

		// The decoder took no packet, as it holds frames to give, so the packet waits for the next turn
		if (avcodec_send_packet(ctx, next.packet.get()) == AVERROR(EAGAIN)) {
			std::lock_guard lock(m_mutex);
			m_waiting.push_front(std::move(next));
		}
	}
}

}
