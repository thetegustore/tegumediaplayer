#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "player/frame_queue.hpp"

#include <functional>

namespace tegu {

// Puts decoded audio frames into a queue, merging frames shorter than a length into one before they
// go in. A queue of a few frames then holds as much audio as that length allows whatever the codec's
// frame size. One producer thread owns the merger.
class audio_frame_merger {
public:
	// The function gives the length in seconds. The merger calls it only when a frame arrives while
	// no samples are held, which is once for each merged or passed-through frame.
	audio_frame_merger(frame_queue& queue, std::function<double()> min_seconds);

	// Takes the frame's samples and leaves the frame empty. A frame at least the length goes into
	// the queue as it is, after the samples held. Shorter frames are held until together they last
	// the length given when the first of them came. Held samples of another serial are dropped, and
	// held samples of another format go into the queue first. A merged frame has the time of its
	// first frame. Returns false when the queue was aborted.
	bool put(AVFrame* frame, int serial, double pts);

	// Puts the samples held into the queue. Returns false when the queue was aborted.
	bool flush();

private:
	bool merge(AVFrame* frame, int serial, double pts);

	frame_queue& m_queue;
	std::function<double()> m_min_seconds;
	av::frame_ptr m_held; // its nb_samples is the room it has, which m_count fills
	int m_count = 0;
	int m_min_samples = 0; // that the held samples go into the queue at
	int m_serial = 0;
	double m_pts = NAN;
};

}
