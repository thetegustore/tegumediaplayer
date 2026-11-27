#include "plugins/plugin_source.hpp"

#include "player/audio_frame_merger.hpp"
#include "player/folder_cover.hpp"
#include "player/video_seek_skip.hpp"
#include "plugins/frame_conversion.hpp"
#include "plugins/plugin_media_info.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"
#include "video/d3d11_device.hpp"

#include <chrono>
#include <cstring>
#include <format>

namespace tegu {

// The frames the player holds at once at most, which the plugin's textures have to cover: those in
// the queue, the one the thread that fills the queue has, one held back during an exact seek and the
// one the renderer shows
static_assert(player_held_frames >= video_queue_frames + 3);

namespace {

// Puts on the frame what the plugin's frame_info messages said
void apply_frame_info(const frame_info_slot& info, AVFrame* frame) {
	frame->chroma_location = AVChromaLocation(info.chroma_location);
	if (info.has_mastering) {
		if (AVMasteringDisplayMetadata* m = av_mastering_display_metadata_create_side_data(frame)) {
			constexpr int64_t precision = 1000000;
			for (int i = 0; i < 3; i++) {
				m->display_primaries[i][0] = av_d2q(info.mastering[i * 2], precision);
				m->display_primaries[i][1] = av_d2q(info.mastering[i * 2 + 1], precision);
			}
			m->white_point[0] = av_d2q(info.mastering[6], precision);
			m->white_point[1] = av_d2q(info.mastering[7], precision);
			m->min_luminance = av_d2q(info.mastering[8], precision);
			m->max_luminance = av_d2q(info.mastering[9], precision);
			m->has_primaries = 1;
			m->has_luminance = 1;
		}
	}
	if (info.has_content_light) {
		if (AVContentLightMetadata* light = av_content_light_metadata_create_side_data(frame)) {
			light->MaxCLL = info.max_cll;
			light->MaxFALL = info.max_fall;
		}
	}
}

}

plugin_source::plugin_source(session& s, source_host& host, plugin_process& process, std::string plugin_name)
	: m_session(s), m_host(host), m_process(process), m_name(std::move(plugin_name)) {
	m_wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

plugin_source::~plugin_source() {
	CloseHandle(m_wake);
	CloseHandle(m_stop);
}

void plugin_source::abort() {
	SetEvent(m_wake);
}

void plugin_source::run() {
	session& s = m_session;

	// Cover art is decoded with the Windows Imaging Component, a COM API
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (open_file()) {
		// The audio track in the user's language, when the plugin opened another. Its audio from the
		// start was passed over while the other track played, so a seek reads it again.
		int preferred = m_messages.preferred_audio_track(s.audio_languages);
		if (preferred >= 0 && preferred != m_audio_track && preferred < s.audio_track_count && m_selects_audio_tracks) {
			select_audio_track(preferred);
			seek(s.start_position, seek_mode::exact);
		} else if (s.start_position > 0) {
			seek(s.start_position, seek_mode::exact);
		}
		start_receivers();

		while (!s.abort) {
			// A plugin that repeats by itself hears of each change
			bool repeat = m_host.repeat();
			if (m_plays_repeat && repeat != m_repeat_sent) {
				int32_t on = repeat ? 1 : 0;
				m_process.send(plugin_command::set_repeat, &on, sizeof(on));
				m_repeat_sent = repeat;
			}

			if (!m_process.running()) {
				lose_process(false);
				break;
			}
			take_messages();
			if (m_process.missed_heartbeats()) {
				lose_process(true);
				break;
			}

			// Requests from the UI
			std::unique_lock lock(s.request_mutex);
			if (s.audio_switch_pending) {
				s.audio_switch_pending = false;
				lock.unlock();
				switch_audio_track();
				continue;
			}

			if (s.device_switch_pending) {
				s.device_switch_pending = false;
				lock.unlock();
				change_device();
				continue;
			}
			if (s.seek_pending) {
				double target = s.seek_target;
				seek_mode mode = s.seek_kind;
				s.seek_pending = false;
				s.seek_running = true;
				lock.unlock();
				seek(target, mode);
				lock.lock();
				s.seek_running = false;
				continue;
			}
			s.request_cv.wait_for(lock, std::chrono::milliseconds(50), [&] { return s.abort || s.audio_switch_pending || s.device_switch_pending || s.seek_pending; });
		}
	}

	SetEvent(m_wake);
	stop_receivers();
	if (m_process.running())
		m_process.send(plugin_command::close);
	if (SUCCEEDED(com))
		CoUninitialize();
}

bool plugin_source::open_file() {
	session& s = m_session;
	m_audio.reset();
	m_video.reset();
	m_gpu_frames.reset();
	m_conversion.reset();
	m_device = m_host.wait_for_device(s);
	if (s.abort)
		return false;
	if (!m_process.start()) {
		fail(format_ui_string(str::plugin_process::cant_start, from_utf8(m_name)));
		return false;
	}

	// The plugin process draws frames on the GPU on the same adapter as the player's device
	std::optional<LUID> adapter = adapter_luid(m_device.Get());
	m_repeat_at_open = m_host.repeat();
	open_payload open = {adapter.value_or(LUID{}), adapter ? 1u : 0u, s.sub_track, m_repeat_at_open ? 1 : 0};
	std::string path = to_utf8(s.path);
	std::vector<uint8_t> payload(sizeof(open));
	std::memcpy(payload.data(), &open, sizeof(open));
	payload.insert(payload.end(), path.begin(), path.end());
	m_process.send(plugin_command::open, payload.data(), uint32_t(payload.size()));

	m_messages = plugin_file_messages();
	std::optional<plugin_process::reply> reply = wait_for_open(m_process, m_wake, m_messages);
	if (!reply) {
		// A process still busy with this file would answer it after the next file's open
		bool crashed = !m_process.running();
		if (s.abort) {
			m_process.kill();
			return false;
		}
		lose_process(!crashed);
		return false;
	}
	if (reply->type == plugin_reply::failed) {
		fail(from_utf8(std::string_view(reinterpret_cast<const char*>(reply->payload.data()), reply->payload.size())));
		return false;
	}

	opened_payload opened;
	if (reply->type != plugin_reply::opened || reply->payload.size() != sizeof(opened) || !m_messages.has_media()) {
		m_process.kill();
		fail(format_ui_string(str::plugin_process::bad_reply, from_utf8(m_name)));
		return false;
	}
	std::memcpy(&opened, reply->payload.data(), sizeof(opened));
	const plugin_media& media = m_messages.media();
	DWORD id = m_process.process_id();
	if (media.channels > 0)
		m_audio = shared_ring::open(shared_name(id, opened.file_number, L"audio"), opened.audio_slots, opened.audio_slot_size);
	if (media.width > 0)
		m_video = shared_ring::open(shared_name(id, opened.file_number, L"video"), opened.video_slots, opened.video_slot_size);
	if ((media.channels > 0 && !m_audio) || (media.width > 0 && !m_video)) {
		fail(std::wstring(ui_string(str::plugin_source::file_memory)));
		return false;
	}
	if (media.width > 0 && opened.video_textures > 0) {
		m_gpu_frames = shared_video_frames::open(m_device.Get(), id, opened.file_number, opened.video_textures);
		if (!m_gpu_frames) {
			fail(std::wstring(ui_string(str::plugin_source::video_textures)));
			return false;
		}
	} else if (media.width > 0) {
		m_conversion = plan_frame_conversion(media.format);
		if (!m_conversion) {
			fail(std::wstring(ui_string(str::plugin_source::video_format)));
			return false;
		}
	}
	publish(opened);
	return true;
}

void plugin_source::publish(const opened_payload& opened) {
	session& s = m_session;
	const plugin_media& media = m_messages.media();
	m_media = media;
	m_plays_repeat = opened.plays_repeat != 0;
	m_selects_audio_tracks = opened.selects_audio_tracks != 0;
	m_handles_seek_mode = opened.handles_seek_mode != 0;
	m_repeat_sent = m_repeat_at_open; // the open told the plugin

	// A file opened again for a new device stays as the player first learned it
	if (s.opened)
		return;

	bool has_audio = media.channels > 0;
	bool has_video = media.width > 0;
	describe_file();
	s.sub_track_count = std::max(media.sub_track_count, 0);
	s.start_time = 0;
	s.audio_track_count = has_audio ? std::max(media.audio_track_count, 1) : 0;
	m_audio_track = std::clamp(media.audio_track, 0, std::max(s.audio_track_count - 1, 0));
	s.audio_track = m_audio_track;
	s.audio_stream = has_audio ? m_messages.audio_stream(m_audio_track) : -1;
	s.video_stream = has_video ? m_messages.video_stream() : -1;
	show_audio_track();
	s.has_audio = has_audio;
	s.has_video = has_video;
	s.rotation = media.rotation;
	s.opened = true;
	if (has_audio)
		m_host.audio_started(s);
	m_host.notify();
}

void plugin_source::describe_file() {
	session& s = m_session;
	media_info info = m_messages.info(s.path, m_name, s.sub_track);
	add_folder_cover(info, s.playlist);
	s.info = std::make_shared<const media_info>(std::move(info));
	double duration = m_messages.media().duration;
	s.duration = duration >= 0 ? duration : NAN;
}

void plugin_source::take_messages() {
	bool changed = false;
	while (std::optional<plugin_process::reply> reply = m_process.wait_reply(nullptr, 0)) {
		if (std::optional<std::span<const uint8_t>> message = file_message(*reply))
			changed = m_messages.take(*message) || changed;
	}
	if (changed) {
		describe_file();
		m_host.notify();
	}
	take_statistics();
}

void plugin_source::take_statistics() {
	session_statistics& stats = m_session.stats;
	const plugin_statistics& posted = m_messages.statistics();
	if (posted.bytes_read)
		stats.bytes_read = *posted.bytes_read;
	if (posted.video_skipped)
		stats.video_skipped_by_source = *posted.video_skipped;
	if (posted.pixel_format)
		stats.set_video_format_name(*posted.pixel_format);

	// Without the plugin's word, frames on the GPU count as decoded there
	stats.gpu_decoding = posted.gpu_decoding.value_or(m_gpu_frames != nullptr);
}

void plugin_source::seek(double target, seek_mode mode) {
	session& s = m_session;

	// A plugin that doesn't take the mode lands as it does, and the frames before the target are skipped
	bool fast = mode == seek_mode::fast && m_handles_seek_mode;
	s.drop_before = fast ? target - fast_seek_window : target;
	s.last_seek_target = target;
	seek_payload payload = {target, ++s.audio_serial, ++s.video_serial, fast ? 1 : 0};
	m_process.send(plugin_command::seek, &payload, sizeof(payload));
	if (m_audio)
		m_host.flush_audio_output();
	if (s.ended.exchange(false))
		m_host.notify();
	m_host.wake_presenter();
}

void plugin_source::switch_audio_track() {
	session& s = m_session;
	if (s.audio_track_count < 2 || !m_selects_audio_tracks)
		return;

	// The new track starts where the plugin stands, and a seek brings both streams back together
	double at = position();
	select_audio_track((m_audio_track + 1) % s.audio_track_count);
	if (!std::isnan(at))
		seek(at, seek_mode::exact);
	m_host.notify();
}

void plugin_source::select_audio_track(int track) {
	session& s = m_session;
	m_audio_track = track;
	s.audio_track = track;
	s.audio_stream = m_messages.audio_stream(track);
	track_payload payload = {track, ++s.audio_serial};
	m_process.send(plugin_command::select_audio_track, &payload, sizeof(payload));
	show_audio_track();
}

void plugin_source::show_audio_track() {
	session& s = m_session;
	if (s.audio_track_count < 2)
		return;

	// "[audio 2/3 Commentary eng]" with the name and language the plugin gave the track
	std::wstring name = m_messages.audio_track_name(m_audio_track);
	std::lock_guard lock(s.info_mutex);
	s.audio_label = L" " + (name.empty() ? format_ui_string(str::audio_track::label, m_audio_track + 1, s.audio_track_count) : format_ui_string(str::audio_track::named_label, m_audio_track + 1, s.audio_track_count, name));
}

void plugin_source::change_device() {
	session& s = m_session;
	if (!m_gpu_frames)
		return; // frames in memory show on any device
	ID3D11Device* device = m_host.wait_for_device(s);
	if (s.abort || device == m_device.Get())
		return;

	double at = position();
	stop_receivers();
	s.video_frames.start();
	s.audio_frames.start();
	m_process.send(plugin_command::close);
	if (!open_file()) {
		end_streams();
		return;
	}
	if (m_audio_track != m_messages.media().audio_track) {
		track_payload payload = {m_audio_track, ++s.audio_serial};
		m_process.send(plugin_command::select_audio_track, &payload, sizeof(payload));
	}
	seek(std::isnan(at) ? 0 : at, seek_mode::exact);
	start_receivers();
}

double plugin_source::position() const {
	const session& s = m_session;
	double t = s.master_time();
	if (std::isnan(t))
		t = s.video_clock.get();
	return std::isnan(t) ? s.last_seek_target.load() : s.media_time(t);
}

void plugin_source::lose_process(bool hung) {
	if (hung)
		m_process.kill();
	m_process.count_failure();
	fail(format_ui_string(hung ? str::plugin_process::stopped_responding : str::plugin_process::stopped, from_utf8(m_name)));
	end_streams();
}

void plugin_source::end_streams() {
	session& s = m_session;
	s.video_finished = s.video_serial.load();
	s.audio_finished = s.audio_serial.load();
	m_host.wake_presenter();
}

void plugin_source::fail(std::wstring reason) {
	session& s = m_session;
	if (s.abort)
		return;
	{
		std::lock_guard lock(s.info_mutex);
		s.error = std::move(reason);
	}
	m_host.notify();
}

void plugin_source::take_loop(const loop_marker& loop) {
	if (!loop.looped || !(loop.end > loop.start))
		return;
	m_session.loop_start = loop.start;
	m_session.loop_length = loop.end - loop.start;
}

// Whether the media ends before the slot. A slot that starts a loop while repeat is off, which the
// player had no loop to end at yet when repeat turned off, ends the media where it starts.
bool plugin_source::reached_end(const loop_marker& loop, double time) {
	if (loop.looped && !m_host.repeat())
		m_session.end_media_at(time);
	return m_session.past_end(time);
}

void plugin_source::start_receivers() {
	if (m_audio)
		m_audio_thread = std::thread([this] { receive_audio(); });
	if (m_video)
		m_video_thread = std::thread([this] { receive_video(); });
}

void plugin_source::stop_receivers() {
	session& s = m_session;
	SetEvent(m_stop);
	s.video_frames.abort();
	s.audio_frames.abort();
	if (m_audio_thread.joinable())
		m_audio_thread.join();
	if (m_video_thread.joinable())
		m_video_thread.join();
	ResetEvent(m_stop);
}

void plugin_source::receive_audio() {
	session& s = m_session;
	av::frame_ptr frame(av_frame_alloc());
	audio_frame_merger merger(s.audio_frames, [this] { return m_host.audio_frame_seconds(); });
	for (;;) {
		HANDLE handles[] = {m_audio->filled_slots(), m_wake, m_stop};
		if (WaitForMultipleObjects(3, handles, FALSE, INFINITE) != WAIT_OBJECT_0)
			return;
		const auto* slot = static_cast<const audio_slot*>(m_audio->next_filled());
		int serial = slot->serial;
		if (serial != s.audio_serial) {
			m_audio->release(); // from before a seek
			continue;
		}
		if (slot->end) {
			m_audio->release();
			if (!merger.flush())
				return;
			s.audio_finished = serial;
			m_host.wake_presenter();
			continue;
		}
		take_loop(slot->loop);
		if (reached_end(slot->loop, slot->time)) {
			m_audio->release();
			if (!merger.flush())
				return;
			s.audio_finished = serial;
			m_host.wake_presenter();
			continue;
		}

		uint32_t channels = std::min<uint32_t>(slot->channels, uint32_t(m_media.channels));
		frame->format = AV_SAMPLE_FMT_FLT;
		frame->sample_rate = int(slot->sample_rate);
		frame->nb_samples = int(slot->frames);
		if (!slot->channel_mask || av_channel_layout_from_mask(&frame->ch_layout, slot->channel_mask) < 0 || frame->ch_layout.nb_channels != int(channels)) {
			av_channel_layout_uninit(&frame->ch_layout);
			av_channel_layout_default(&frame->ch_layout, int(channels));
		}
		bool copied = channels > 0 && av_frame_get_buffer(frame.get(), 0) >= 0;
		if (copied)
			std::memcpy(frame->data[0], slot + 1, size_t(slot->frames) * channels * sizeof(float));
		double time = slot->time;
		m_audio->release();
		if (!copied) {
			av_frame_unref(frame.get());
			continue;
		}

		s.stats.audio_decoded++;
		if (!merger.put(frame.get(), serial, time))
			return;
	}
}

void plugin_source::receive_video() {
	session& s = m_session;
	const video_format& format = m_media.format;
	bool rgb = !format.has_chroma();
	video_layout layout = layout_video(m_media.width, m_media.height, format);
	av::frame_ptr frame(av_frame_alloc());
	video_seek_skip seek_skip;
	int serial = -1;
	for (;;) {
		HANDLE handles[] = {m_video->filled_slots(), m_wake, m_stop};
		if (WaitForMultipleObjects(3, handles, FALSE, INFINITE) != WAIT_OBJECT_0)
			return;
		const auto* slot = static_cast<const video_slot*>(m_video->next_filled());
		if (slot->serial != s.video_serial) {
			m_video->release(); // from before a seek
			continue;
		}
		if (slot->serial != serial) {
			serial = slot->serial;
			seek_skip.restart(s.drop_before);
		}
		if (slot->end) {
			m_video->release();
			// When the seek target was past the last frame, the last frame shows instead of nothing
			if (seek_skip.has_held() && !s.video_frames.put(seek_skip.held(), serial, seek_skip.held_pts(), seek_skip.held_duration()))
				return;
			s.video_finished = serial;
			m_host.wake_presenter();
			continue;
		}
		take_loop(slot->loop);
		if (reached_end(slot->loop, slot->time)) {
			m_video->release();
			s.video_finished = serial;
			m_host.wake_presenter();
			continue;
		}

		// A frame on the GPU refers to its texture, which stays locked until the frame goes. A frame in
		// memory is a copy.
		bool copied = false;
		if (m_gpu_frames) {
			copied = m_gpu_frames->take(slot->texture, m_media.width, m_media.height, frame.get());
		} else {
			frame->format = m_conversion->format;
			frame->width = m_media.width;
			frame->height = m_media.height;
			copied = av_frame_get_buffer(frame.get(), 0) >= 0;
			if (copied)
				copy_frame_pixels(format, *m_conversion, layout, reinterpret_cast<const uint8_t*>(slot + 1), frame.get());
		}
		apply_frame_info(slot->info, frame.get());
		frame->color_primaries = AVColorPrimaries(m_media.color_primaries);
		frame->color_trc = AVColorTransferCharacteristic(m_media.color_transfer);
		frame->colorspace = rgb ? AVCOL_SPC_RGB : AVColorSpace(m_media.color_matrix);
		frame->color_range = rgb || m_media.full_range ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
		double pts = slot->time;
		double duration = slot->duration;
		m_video->release();
		if (!copied) {
			av_frame_unref(frame.get());
			continue;
		}

		s.stats.video_decoded++;
		s.stats.video_format = m_gpu_frames ? m_gpu_frames->pixel_format() : frame->format;
		if (seek_skip.skip(frame.get(), pts, duration))
			continue;
		if (!s.video_frames.put(frame.get(), serial, pts, duration))
			return;
	}
}

}
