#include "player/ffmpeg_source/packet_queue.hpp"

namespace tegu {

namespace {

// Restart packets carry this address in AVPacket::opaque, the field FFmpeg leaves to its users
char restart_marker;

}

packet_queue::~packet_queue() {
	clear_locked();
}

void packet_queue::put(AVPacket* pkt) {
	AVPacket* owned = av_packet_alloc();
	av_packet_move_ref(owned, pkt);

	std::lock_guard lock(m_mutex);
	m_packets.push_back({owned, m_serial.load()});
	m_bytes += owned->size + int64_t(sizeof(AVPacket));
	m_duration += owned->duration;
	m_cv.notify_one();
}

void packet_queue::put_end(int stream_index) {
	AVPacket* pkt = av_packet_alloc();
	pkt->stream_index = stream_index;
	put(pkt);
	av_packet_free(&pkt);
}

void packet_queue::put_restart(int stream_index) {
	AVPacket* pkt = av_packet_alloc();
	pkt->stream_index = stream_index;
	pkt->opaque = &restart_marker;
	put(pkt);
	av_packet_free(&pkt);
}

bool packet_queue::is_restart(const AVPacket* pkt) {
	return pkt->opaque == &restart_marker;
}

void packet_queue::flush() {
	std::lock_guard lock(m_mutex);
	clear_locked();
	m_serial++;
}

void packet_queue::abort() {
	std::lock_guard lock(m_mutex);
	m_aborted = true;
	m_cv.notify_all();
}

void packet_queue::start() {
	std::lock_guard lock(m_mutex);
	m_aborted = false;
}

bool packet_queue::get(AVPacket* pkt, int& serial) {
	std::unique_lock lock(m_mutex);
	m_cv.wait(lock, [this] { return m_aborted || !m_packets.empty(); });
	if (m_aborted)
		return false;

	entry e = m_packets.front();
	m_packets.pop_front();
	m_bytes -= e.pkt->size + int64_t(sizeof(AVPacket));
	m_duration -= e.pkt->duration;

	av_packet_move_ref(pkt, e.pkt);
	av_packet_free(&e.pkt);
	serial = e.serial;
	return true;
}

int packet_queue::count() const {
	std::lock_guard lock(m_mutex);
	return int(m_packets.size());
}

int64_t packet_queue::bytes() const {
	std::lock_guard lock(m_mutex);
	return m_bytes;
}

int64_t packet_queue::duration() const {
	std::lock_guard lock(m_mutex);
	return m_duration;
}

void packet_queue::clear_locked() {
	for (entry& e : m_packets)
		av_packet_free(&e.pkt);
	m_packets.clear();
	m_bytes = 0;
	m_duration = 0;
}

}
