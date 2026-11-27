#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace tegu {

// A decoded frame with its presentation time in seconds. The serial is the one its stream had when
// the frame was decoded.
template <typename Frame>
struct queued_frame {
	Frame frame;
	int serial = 0;
	double pts = 0;      // NAN when the stream gives none
	double duration = 0; // seconds
	int consumed = 0;    // samples of an audio frame the consumer has taken so far
};

// A fixed-size ring of decoded frames between one producer thread and one consumer thread. The
// producer waits for room, and the consumer polls without waiting. The slots keep their frames'
// memory, so a producer that writes into writable() reuses it.
template <typename Frame>
class frame_queue {
public:
	using slot = queued_frame<Frame>;

	// The callback runs on the producer thread after each push.
	explicit frame_queue(int capacity, std::function<void()> on_push = {}) : m_frames(size_t(capacity)), m_on_push(std::move(on_push)) {}

	frame_queue(const frame_queue&) = delete;
	frame_queue& operator=(const frame_queue&) = delete;

	// For the producer. Waits for a free slot, and returns nullptr when the queue was aborted.
	slot* writable() {
		std::unique_lock lock(m_mutex);
		m_cv.wait(lock, [this] { return m_aborted || m_size < int(m_frames.size()); });
		if (m_aborted)
			return nullptr;
		return &m_frames[size_t(m_write)];
	}

	void push() {
		{
			std::lock_guard lock(m_mutex);
			m_write = (m_write + 1) % int(m_frames.size());
			m_size++;
		}
		if (m_on_push)
			m_on_push();
	}

	// For the producer. Waits for a free slot and swaps the frame into it, so the frame takes the
	// slot's old memory. Returns false when the queue was aborted.
	bool put(Frame& frame, int serial, double pts, double duration) {
		slot* s = writable();
		if (!s)
			return false;
		std::swap(s->frame, frame);
		s->serial = serial;
		s->pts = pts;
		s->duration = duration;
		s->consumed = 0;
		push();
		return true;
	}

	// For the consumer. The oldest frame and the one after it, or nullptr when there is none.
	slot* peek() {
		std::lock_guard lock(m_mutex);
		return m_size > 0 ? &m_frames[size_t(m_read)] : nullptr;
	}

	slot* peek_next() {
		std::lock_guard lock(m_mutex);
		return m_size > 1 ? &m_frames[size_t((m_read + 1) % int(m_frames.size()))] : nullptr;
	}

	// Lets go of what the oldest frame holds, such as a texture, and frees its slot
	void pop() {
		std::lock_guard lock(m_mutex);
		if (m_size == 0)
			return;
		m_frames[size_t(m_read)].frame.clear();
		m_read = (m_read + 1) % int(m_frames.size());
		m_size--;
		m_cv.notify_one();
	}

	// Makes writable() return nullptr until start() is called again.
	void abort() {
		std::lock_guard lock(m_mutex);
		m_aborted = true;
		m_cv.notify_all();
	}

	void start() {
		std::lock_guard lock(m_mutex);
		m_aborted = false;
	}

	int size() const {
		std::lock_guard lock(m_mutex);
		return m_size;
	}

private:
	std::vector<slot> m_frames;
	std::function<void()> m_on_push;
	mutable std::mutex m_mutex;
	std::condition_variable m_cv;
	int m_read = 0;
	int m_write = 0;
	int m_size = 0;
	bool m_aborted = false;
};

}
