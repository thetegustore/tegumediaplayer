#pragma once

#include <atomic>
#include <cmath>
#include <mutex>

namespace tegu {

// Seconds on a monotonic timeline, the time base of every clock.
double clock_time();

// A playback position that advances with clock_time() while not paused, by its speed for each second
// of clock_time().
//
// The clock belongs to a stream's serial. Once the stream is flushed for a seek, get() returns
// NAN until the clock is set again with the new serial.
class clock {
public:
	explicit clock(const std::atomic<int>& stream_serial);

	double get() const;

	// The position for the user to see: get(), or the start of the stream while the position is still
	// before it, such as while the device holds the stream's first samples
	double shown() const;

	void set(double pts, int serial);

	// The position at the time. For a new serial, start is where the stream begins, which shown()
	// reads until the position reaches it.
	void set_at(double pts, int serial, double time, double start);
	void set_paused(bool paused);

	// The position goes on from where it is at the new speed, which must be above 0
	void set_speed(double speed);

	// Takes the other clock's position and start when this one is unset or more than max_drift away
	// from it.
	void sync_to(const clock& other, double max_drift);

	double last_updated() const;

private:
	double get_locked(double now) const;

	const std::atomic<int>& m_stream_serial;
	mutable std::mutex m_mutex;
	double m_pts = 0;          // the position at m_last_updated
	double m_last_updated = 0; // in clock_time()
	double m_speed = 1;
	int m_serial = -1;
	bool m_paused = false;
	double m_start = NAN; // of the stream, until the position reaches it
};

}
