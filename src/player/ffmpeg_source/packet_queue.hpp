#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>

namespace tegu {

// Demuxed packets of one stream, waiting for its decoder.
//
// Each flush starts a new serial of the stream. Packets carry the serial they were queued under, and
// everything downstream (decoders, frames, clocks) compares serials to drop data from before a seek.
class packet_queue {
public:
	// The serial is the stream's, which the session keeps for the player's side to compare with.
	explicit packet_queue(std::atomic<int>& serial) : m_serial(serial) {}
	~packet_queue();

	packet_queue(const packet_queue&) = delete;
	packet_queue& operator=(const packet_queue&) = delete;

	// Takes over the packet's data. A packet without data tells the decoder the stream ended.
	void put(AVPacket* pkt);
	void put_end(int stream_index);

	// Tells the decoder to output what it holds and start over as at the start of the stream,
	// within the same serial
	void put_restart(int stream_index);
	static bool is_restart(const AVPacket* pkt);

	// Drops all queued packets and starts a new serial.
	void flush();

	// Makes get() return false until start() is called again.
	void abort();
	void start();

	// Waits for a packet. Returns false when the queue was aborted.
	bool get(AVPacket* pkt, int& serial);

	int serial() const { return m_serial.load(); }

	int count() const;
	int64_t bytes() const;
	int64_t duration() const; // in stream time base

private:
	struct entry {
		AVPacket* pkt;
		int serial;
	};

	void clear_locked();

	mutable std::mutex m_mutex;
	std::condition_variable m_cv;
	std::deque<entry> m_packets;
	std::atomic<int>& m_serial;
	bool m_aborted = false;
	int64_t m_bytes = 0;
	int64_t m_duration = 0;
};

}
