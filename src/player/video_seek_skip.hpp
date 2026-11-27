#pragma once

#include <cmath>
#include <utility>

namespace tegu {

// What video_seek_skip does to a frame type with clear() and empty() members, such as video_frame
struct member_frame_ops {
	template <typename Frame>
	static void clear(Frame& frame) { frame.clear(); }
	template <typename Frame>
	static bool empty(const Frame& frame) { return frame.empty(); }
};

// After an exact seek, a video stream skips the frames that end before the target, since the stream
// starts at a moment before it. The last frame it skips is held, so a target past the stream's last
// frame still shows that frame. Frames swap with the held one, and Ops clears a frame and tells
// whether one is empty.
template <typename Frame, typename Ops = member_frame_ops>
class video_seek_skip {
public:
	video_seek_skip() = default;
	explicit video_seek_skip(Frame held) : m_held(std::move(held)) {}

	// A new serial of the stream starts, which skips frames that end before the time, in seconds of
	// stream time, or none for NAN.
	void restart(double skip_before) {
		m_until = skip_before;
		Ops::clear(m_held);
	}

	// Whether the frame comes before the target. A skipped frame becomes the held one, and the frame
	// is left empty.
	bool skip(Frame& frame, double pts, double duration) {
		if (std::isnan(m_until))
			return false;
		// The frame showing at the target is the one to keep, with 1 ms of tolerance for rounding
		if (!std::isnan(pts) && pts + duration < m_until + 0.001) {
			std::swap(m_held, frame);
			Ops::clear(frame);
			m_held_pts = pts;
			m_held_duration = duration;
			return true;
		}
		m_until = NAN;
		Ops::clear(m_held);
		return false;
	}

	// The last skipped frame, for when the stream ended before the target
	Frame& held() { return m_held; }
	bool has_held() const { return !Ops::empty(m_held); }
	double held_pts() const { return m_held_pts; }
	double held_duration() const { return m_held_duration; }

private:
	double m_until = NAN;
	Frame m_held;
	double m_held_pts = NAN;
	double m_held_duration = 0;
};

}
