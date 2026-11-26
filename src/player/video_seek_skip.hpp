#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <cmath>

namespace tegu {

// After an exact seek, a video stream skips the frames that end before the target, since the stream
// starts at a moment before it. The last frame it skips is held, so a target past the stream's last
// frame still shows that frame.
class video_seek_skip {
public:
	// A new serial of the stream starts, which skips frames that end before the time, in seconds of
	// stream time, or none for NAN.
	void restart(double skip_before) {
		m_until = skip_before;
		av_frame_unref(m_held.get());
	}

	// Whether the frame comes before the target. A skipped frame moves into the held one.
	bool skip(AVFrame* frame, double pts, double duration) {
		if (std::isnan(m_until))
			return false;
		// The frame showing at the target is the one to keep, with 1 ms of tolerance for rounding
		if (!std::isnan(pts) && pts + duration < m_until + 0.001) {
			av_frame_unref(m_held.get());
			av_frame_move_ref(m_held.get(), frame);
			m_held_pts = pts;
			m_held_duration = duration;
			return true;
		}
		m_until = NAN;
		av_frame_unref(m_held.get());
		return false;
	}

	// The last skipped frame, for when the stream ended before the target. Empty when none is held.
	AVFrame* held() { return m_held.get(); }
	bool has_held() const { return m_held->buf[0] != nullptr; }
	double held_pts() const { return m_held_pts; }
	double held_duration() const { return m_held_duration; }

private:
	double m_until = NAN;
	av::frame_ptr m_held{av_frame_alloc()};
	double m_held_pts = NAN;
	double m_held_duration = 0;
};

}
