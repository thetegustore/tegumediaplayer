#include "player/clock.hpp"

#include <cassert>
#include <chrono>
#include <cmath>

namespace tegu {

double clock_time() {
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

clock::clock(const std::atomic<int>& stream_serial) : m_stream_serial(stream_serial) {
}

double clock::get() const {
	std::lock_guard lock(m_mutex);
	return get_locked(clock_time());
}

double clock::shown() const {
	std::lock_guard lock(m_mutex);
	double position = get_locked(clock_time());
	return position < m_start ? m_start : position;
}

void clock::set(double pts, int serial) {
	set_at(pts, serial, clock_time(), pts);
}

void clock::set_at(double pts, int serial, double time, double start) {
	std::lock_guard lock(m_mutex);
	if (serial != m_serial)
		m_start = start;
	else if (pts >= m_start)
		m_start = NAN;
	m_pts = pts;
	m_last_updated = time;
	m_serial = serial;
}

void clock::set_paused(bool paused) {
	std::lock_guard lock(m_mutex);
	if (paused == m_paused)
		return;

	// Rebase so the paused time doesn't count
	double now = clock_time();
	if (paused)
		m_pts += (now - m_last_updated) * m_speed;
	m_last_updated = now;
	m_paused = paused;
}

void clock::set_speed(double speed) {
	assert(speed > 0);
	std::lock_guard lock(m_mutex);
	double now = clock_time();
	if (!m_paused)
		m_pts += (now - m_last_updated) * m_speed;
	m_last_updated = now;
	m_speed = speed;
}

void clock::sync_to(const clock& other, double max_drift) {
	double theirs;
	double their_start;
	int their_serial;
	{
		std::lock_guard lock(other.m_mutex);
		theirs = other.get_locked(clock_time());
		their_start = other.m_start;
		their_serial = other.m_serial;
	}
	if (std::isnan(theirs))
		return;

	std::lock_guard lock(m_mutex);
	double now = clock_time();
	double mine = get_locked(now);
	if (std::isnan(mine) || std::fabs(mine - theirs) > max_drift) {
		m_pts = theirs;
		m_last_updated = now;
		m_serial = their_serial;
		m_start = their_start;
	}
}

double clock::last_updated() const {
	std::lock_guard lock(m_mutex);
	return m_last_updated;
}

double clock::get_locked(double now) const {
	if (m_serial != m_stream_serial.load())
		return NAN;
	return m_paused ? m_pts : m_pts + (now - m_last_updated) * m_speed;
}

}
