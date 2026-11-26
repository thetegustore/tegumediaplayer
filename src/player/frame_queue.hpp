#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <vector>

namespace tegu {

// A decoded frame with its presentation time in seconds. The serial is the one its stream had when
// the frame was decoded.
struct queued_frame {
	AVFrame* frame = nullptr;
	int serial = 0;
	double pts = 0;      // NAN when the stream gives none
	double duration = 0; // seconds
	int consumed = 0;    // samples of an audio frame the consumer has taken so far
};

// A fixed-size ring of decoded frames between one producer thread and one consumer thread.
// The producer waits for room, and the consumer polls without waiting.
class frame_queue {
public:
	// The callback runs on the producer thread after each push.
	frame_queue(int capacity, std::function<void()> on_push = {});
	~frame_queue();

	frame_queue(const frame_queue&) = delete;
	frame_queue& operator=(const frame_queue&) = delete;

	// For the producer. Waits for a free slot, and returns nullptr when the queue was aborted.
	queued_frame* writable();
	void push();

	// For the producer. Waits for a free slot and moves the frame into it. Returns false when the
	// queue was aborted.
	bool put(AVFrame* frame, int serial, double pts, double duration);

	// For the consumer. The oldest frame and the one after it, or nullptr when there is none.
	queued_frame* peek();
	queued_frame* peek_next();
	void pop();

	// Makes writable() return nullptr until start() is called again.
	void abort();
	void start();

	int size() const;

private:
	std::vector<queued_frame> m_frames;
	std::function<void()> m_on_push;
	mutable std::mutex m_mutex;
	std::condition_variable m_cv;
	int m_read = 0;
	int m_write = 0;
	int m_size = 0;
	bool m_aborted = false;
};

}
