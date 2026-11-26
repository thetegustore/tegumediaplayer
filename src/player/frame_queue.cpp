#include "player/frame_queue.hpp"

namespace tegu {

frame_queue::frame_queue(int capacity, std::function<void()> on_push)
	: m_frames(capacity), m_on_push(std::move(on_push)) {
	for (queued_frame& f : m_frames)
		f.frame = av_frame_alloc();
}

frame_queue::~frame_queue() {
	for (queued_frame& f : m_frames)
		av_frame_free(&f.frame);
}

queued_frame* frame_queue::writable() {
	std::unique_lock lock(m_mutex);
	m_cv.wait(lock, [this] { return m_aborted || m_size < int(m_frames.size()); });
	if (m_aborted)
		return nullptr;
	return &m_frames[m_write];
}

void frame_queue::push() {
	{
		std::lock_guard lock(m_mutex);
		m_write = (m_write + 1) % int(m_frames.size());
		m_size++;
	}
	if (m_on_push)
		m_on_push();
}

bool frame_queue::put(AVFrame* frame, int serial, double pts, double duration) {
	queued_frame* slot = writable();
	if (!slot)
		return false;
	av_frame_move_ref(slot->frame, frame);
	slot->serial = serial;
	slot->pts = pts;
	slot->duration = duration;
	slot->consumed = 0;
	push();
	return true;
}

queued_frame* frame_queue::peek() {
	std::lock_guard lock(m_mutex);
	return m_size > 0 ? &m_frames[m_read] : nullptr;
}

queued_frame* frame_queue::peek_next() {
	std::lock_guard lock(m_mutex);
	return m_size > 1 ? &m_frames[(m_read + 1) % int(m_frames.size())] : nullptr;
}

void frame_queue::pop() {
	std::lock_guard lock(m_mutex);
	if (m_size == 0)
		return;
	av_frame_unref(m_frames[m_read].frame);
	m_read = (m_read + 1) % int(m_frames.size());
	m_size--;
	m_cv.notify_one();
}

void frame_queue::abort() {
	std::lock_guard lock(m_mutex);
	m_aborted = true;
	m_cv.notify_all();
}

void frame_queue::start() {
	std::lock_guard lock(m_mutex);
	m_aborted = false;
}

int frame_queue::size() const {
	std::lock_guard lock(m_mutex);
	return m_size;
}

}
