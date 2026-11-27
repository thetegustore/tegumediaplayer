// The presenter thread owns the renderer, shows each video frame when the master clock reaches it,
// and notices the end of playback. The timing follows ffplay's video_refresh.

#include "player/player.hpp"

#include "player/session.hpp"
#include "ui_strings.hpp"
#include "util/power_request.hpp"
#include "video/renderer.hpp"

#include <algorithm>

namespace tegu {

namespace {

// Sync thresholds from ffplay, in seconds
constexpr double sync_threshold_min = 0.04;
constexpr double sync_threshold_max = 0.1;
constexpr double framedup_threshold = 0.1;
constexpr double no_sync_threshold = 10.0;

// Seconds between attempts to make a renderer after one couldn't be made
constexpr double renderer_retry = 1.0;

// Time between two frames, falling back to the earlier frame's duration when the timestamps don't
// give a usable gap
double frame_gap(double pts, double duration, double next_pts, double max_frame_duration) {
	double gap = next_pts - pts;
	if (std::isnan(gap) || gap <= 0 || gap > max_frame_duration)
		return duration;
	return gap;
}

// How long to show the current frame, stretched or shortened to follow the master clock
double target_delay(const session& s, double delay) {
	double diff = s.video_clock.get() - s.master_time();
	double threshold = std::clamp(delay, sync_threshold_min, sync_threshold_max);
	if (!std::isnan(diff) && std::fabs(diff) < s.max_frame_duration) {
		if (diff <= -threshold)
			delay = std::max(0.0, delay + diff);
		else if (diff >= threshold && delay > framedup_threshold)
			delay += diff;
		else if (diff >= threshold)
			delay *= 2;
	}
	return delay;
}

}

void player::present_main() {
	// Saving images encodes with WIC, a COM API
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	std::unique_ptr<renderer> r = make_renderer();
	double renderer_made = clock_time();
	std::unique_ptr<pixel_image> picture_now; // kept for a renderer that replaces this one
	std::shared_ptr<const media_info> cover_shown; // the file whose cover art the renderer has in place of picture_now
	power_request awake(ui_string(str::player::power_request_reason).data());

	// High-resolution timers need Windows 10 version 1803. Without any timer, the wait times out in
	// whole milliseconds.
	HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	if (!timer)
		timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
	std::shared_ptr<session> shown;
	bool redraw = true;
	bool picture_shown = false;

	// The visualizer, and whether the renderer has a picture of it in place of a video frame
	std::shared_ptr<plugin_visualizer> visualizer;
	bool visual_shown = false;
	video_frame visual_frame;

	while (!m_quit) {
		std::shared_ptr<session> s = current();
		if (std::shared_ptr<plugin_visualizer> v = current_visualizer(); v != visualizer) {
			if (visualizer)
				visualizer->hide();
			visualizer = std::move(v);
		}

		// A lost device gets a new renderer at once, and a renderer that couldn't be made is tried
		// again now and then. The video decoder then moves to the new device.
		if ((r && r->lost()) || (!r && clock_time() - renderer_made > renderer_retry)) {
			{
				std::lock_guard lock(m_device_mutex);
				m_device_ready = false;
			}
			r.reset(); // a window takes one swap chain at a time
			r = make_renderer();
			renderer_made = clock_time();
			if (r && picture_now)
				r->set_picture(*picture_now);
			cover_shown.reset();
			picture_shown = false;
			visual_shown = false;
			redraw = true;
			if (r && s) {
				{
					std::lock_guard lock(s->request_mutex);
					s->device_switch_pending = true;
				}
				s->request_cv.notify_all();
			}
		}

		if (m_window_changed.exchange(false)) {
			if (r)
				r->window_changed();
			redraw = true;
		}

		if (m_video_options_changed.exchange(false)) {
			if (r) {
				std::lock_guard lock(m_options_mutex);
				r->set_options(m_video_options);
			}
			redraw = true;
		}

		std::unique_ptr<pixel_image> new_picture;
		{
			std::lock_guard lock(m_picture_mutex);
			new_picture = std::move(m_new_picture);
		}
		if (new_picture) {
			picture_now = std::move(new_picture);
			if (r && !cover_shown)
				r->set_picture(*picture_now);
			redraw = true;
		}

		// A visualizer's picture stays from one file to the next, until the next file turns out to have
		// video. A visualizer that failed tries again with the next file.
		if (s != shown) {
			shown = s;
			if (r && !visual_shown)
				r->clear();
			if (visualizer && visualizer->failed())
				visualizer->hide();
			redraw = true;
		}

		// The visualizer draws while a file without video is open, and while a file opens, so it goes
		// on from one file to the next
		bool visualize = r && visualizer && !visualizer->unusable() && s && !(s->opened && s->has_video);
		if (visualize) {
			RECT client = {};
			GetClientRect(m_video_window, &client);
			visualizer->show(r->device(), UINT(std::max<LONG>(client.right, 1)), UINT(std::max<LONG>(client.bottom, 1)));
		} else if (visualizer) {
			visualizer->hide();
		}
		if (visualize && !s->paused && visualizer->take_picture(visual_frame)) {
			r->upload(visual_frame, 0);
			visual_frame.clear();
			visual_shown = true;
			redraw = true;
		}
		if (visual_shown && (!visualize || visualizer->failed())) {
			r->clear();
			visual_shown = false;
			redraw = true;
		}

		// The picture shows while no file is open, and stands in for the video of files that have
		// none. It is the file's cover art when the file has any. A visualizer's picture takes its
		// place.
		bool show_picture = (!s || (s->opened && !s->has_video)) && !visual_shown;
		std::shared_ptr<const media_info> info = s ? s->info.load() : nullptr;
		std::shared_ptr<const media_info> cover = show_picture && info && !info->cover.empty() ? info : nullptr;
		if (r && cover != cover_shown) {
			if (cover)
				r->set_picture(cover->cover);
			else if (picture_now)
				r->set_picture(*picture_now);
			cover_shown = cover;
			redraw = true;
		}
		if (show_picture != picture_shown && r) {
			picture_shown = show_picture;
			r->show_picture(show_picture);
			redraw = true;
		}

		double wait = 0.1;
		if (s)
			wait = present(*s, r.get(), redraw);
		if (redraw && r) {
			r->wait_ready();
			r->draw();
			redraw = false;
		}

		// Playing video keeps the display on, and playing audio keeps the system awake
		bool playing = s && s->opened && !s->paused;
		if (!playing)
			awake.set(power_request::level::none);
		else if ((s->has_video && !s->video_is_picture) || visual_shown)
			awake.set(power_request::level::display);
		else
			awake.set(power_request::level::system);

		std::unique_ptr<frame_request> request;
		{
			std::lock_guard lock(m_frame_request_mutex);
			request = std::move(m_frame_request);
		}
		if (request && request->view)
			request->done.set_value(r && r->save_view(request->path.c_str()));
		else if (request)
			request->done.set_value(r && s && !std::isnan(s->shown_time.load()) && r->save_frame(request->path.c_str()));

		// The visualizer's next picture wakes this thread too, except while paused, when none shows
		HANDLE handles[3] = {m_presenter_wake};
		DWORD count = 1;
		DWORD timeout = DWORD(std::ceil(wait * 1000));
		if (timer) {
			LARGE_INTEGER due;
			due.QuadPart = -std::max<LONGLONG>(1, std::llround(wait * 1e7));
			SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
			handles[count++] = timer;
			timeout = INFINITE;
		}
		HANDLE picture = visualize && !s->paused ? visualizer->picture_ready() : nullptr;
		if (picture)
			handles[count++] = picture;
		DWORD woken = WaitForMultipleObjects(count, handles, FALSE, timeout);
		if (picture && woken == WAIT_OBJECT_0 + count - 1)
			visualizer->picture_signaled();
	}

	if (timer)
		CloseHandle(timer);
	if (visualizer)
		visualizer->hide();
	shown.reset();
	r.reset();
	if (SUCCEEDED(com))
		CoUninitialize();
}

std::unique_ptr<renderer> player::make_renderer() {
	auto r = std::make_unique<renderer>();
	if (!r->create(m_video_window))
		r.reset();
	if (r) {
		std::lock_guard lock(m_options_mutex);
		r->set_options(m_video_options);
	}
	{
		std::lock_guard lock(m_device_mutex);
		m_device = r ? r->device() : nullptr;
		m_device_ready = true;
	}
	m_device_cv.notify_all();
	return r;
}

double player::present(session& s, renderer* r, bool& redraw) {
	presenter_state& p = s.presenter;
	double now = clock_time();
	double speed = m_speed;

	// Paused time doesn't count toward the current frame's display time
	bool paused = s.paused;
	if (paused != p.was_paused) {
		if (paused)
			p.pause_start = now;
		else
			p.frame_timer += now - p.pause_start;
		p.was_paused = paused;
	}

	if (!s.opened || !s.has_video) {
		check_ended(s);
		return 0.1;
	}

	for (;;) {
		auto* vp = s.video_frames.peek();
		if (!vp) {
			check_ended(s);
			return 0.1;
		}
		if (vp->serial != s.video_serial || s.past_end(vp->pts)) {
			s.video_frames.pop();
			continue;
		}

		// The first frame after a seek and a stepped frame show at once, even while paused
		bool immediate = vp->serial != p.shown_serial || s.step;
		if (paused && !immediate)
			return 0.1;

		if (immediate) {
			// While paused, the pause counts from this frame on, or resuming would hold this
			// frame for the time already paused before it
			p.frame_timer = now;
			p.pause_start = now;
		} else {
			// Frame gaps are in media time, which passes speed times as fast as clock_time()
			double delay = target_delay(s, frame_gap(p.last_pts, p.last_duration, vp->pts, s.max_frame_duration)) / speed;
			if (now < p.frame_timer + delay)
				return std::min(p.frame_timer + delay - now, 0.1);
			p.frame_timer += delay;
			if (delay > 0 && now - p.frame_timer > sync_threshold_max)
				p.frame_timer = now;
		}

		// After an exact seek the first frame starts before the target it covers, which the position
		// shows until it passes
		if (!std::isnan(vp->pts))
			s.video_clock.set_at(vp->pts, vp->serial, clock_time(), std::max(vp->pts, s.drop_before.load()));
		s.external_clock.sync_to(s.video_clock, no_sync_threshold);

		// Skip a frame that is already late for the next one
		if (!immediate) {
			auto* next = s.video_frames.peek_next();
			if (next && next->serial == vp->serial && now > p.frame_timer + frame_gap(vp->pts, vp->duration, next->pts, s.max_frame_duration) / speed) {
				p.last_pts = vp->pts;
				p.last_duration = vp->duration;
				s.video_frames.pop();
				s.stats.video_skipped++;
				continue;
			}
		}

		if (r) {
			r->upload(vp->frame, s.rotation);
			redraw = true;
		}
		p.last_pts = vp->pts;
		p.last_duration = vp->duration;
		p.shown_serial = vp->serial;
		s.shown_serial = vp->serial;
		s.shown_time = std::isnan(vp->pts) ? 0.0 : vp->pts - s.start_time;
		s.shown_duration = vp->duration;
		s.video_frames.pop();
		s.stats.video_shown++;
		s.step = false;

		// Present this frame, then come back for the next one
		return 0;
	}
}

void player::check_ended(session& s) {
	if (!s.opened || s.ended)
		return;
	bool video_done = !s.has_video || (s.video_finished == s.video_serial && s.video_frames.size() == 0);

	// The audio ends once the output has played its last sample, which it holds for a while after it
	// took it. Pausing or seeking before then would cut it off.
	int serial = s.audio_serial;
	double played = s.audio_clock.get();
	double last = s.audio_taken_until;
	bool audio_done = !s.has_audio || (s.audio_finished == serial && s.audio_frames.size() == 0 && s.audio_drained == serial && (std::isnan(last) || played >= last));
	if (!video_done || !audio_done)
		return;

	if (m_repeat) {
		// Until the seek flushes the queues, the streams still look finished
		if (s.seek_requested())
			return;
		request_seek(s, 0, seek_mode::exact);
		return;
	}
	s.ended = true;
	apply_pause(s, true);
	notify();
}

}
