// The read thread demuxes packets into the queues, and carries out the requests that change what is
// read or decoded, such as seeks.

#include "player/ffmpeg_source/ffmpeg_source.hpp"

#include <chrono>

namespace tegu {

namespace {

// Demuxing pauses once the queues hold this much, as in ffplay
constexpr int64_t max_queue_bytes = 15 * 1024 * 1024;
constexpr int min_queue_packets = 25;

// While scrubbing, a fast seek waits this long for the previous one to show a frame
constexpr double scrub_wait = 0.25;

// How far before its target a fast seek may land. Files with sparse keyframes, down to one for the
// whole file, would otherwise show a frame far from where the user points.
constexpr double fast_seek_window = 1.0;

bool has_enough_packets(const packet_queue& q, const AVStream* st) {
	if (!st || av::is_attached_picture(st))
		return true;
	int64_t duration = q.duration();
	return q.count() > min_queue_packets && (duration == 0 || av_q2d(st->time_base) * double(duration) > 1.0);
}

}

void ffmpeg_source::run() {
	session& s = m_session;

	// A cover picture in the file's folder is decoded with the Windows Imaging Component, a COM API
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (open_streams()) {
		if (s.start_position > 0)
			do_seek(s.start_position, seek_mode::exact);
		read_packets();
	}

	m_video_packets.abort();
	m_audio_packets.abort();
	s.video_frames.abort();
	s.audio_frames.abort();
	if (m_video_thread.joinable())
		m_video_thread.join();
	if (m_audio_thread.joinable())
		m_audio_thread.join();
	if (SUCCEEDED(com))
		CoUninitialize();
}

void ffmpeg_source::read_packets() {
	session& s = m_session;
	AVFormatContext* ic = m_format.get();
	av::packet_ptr pkt(av_packet_alloc());
	bool eof = false;
	double last_seek_time = 0;
	int last_seek_serial = -1;
	bool last_seek_fast = false;
	double rate_start = clock_time();
	int64_t rate_start_bytes = 0;

	while (!s.abort) {
		// The bytes read and their rate over each second. The reader waits at most 10 ms at a time,
		// so the rate keeps up while it waits.
		if (ic->pb) {
			int64_t bytes = ic->pb->bytes_read;
			s.stats.bytes_read = bytes;
			double now = clock_time();
			if (now - rate_start >= 1) {
				s.stats.read_rate = double(bytes - rate_start_bytes) * 8 / (now - rate_start);
				rate_start = now;
				rate_start_bytes = bytes;
			}
		}

		// Requests from the UI
		bool scrub_waiting = false;
		{
			std::unique_lock lock(s.request_mutex);
			if (s.audio_switch_pending) {
				s.audio_switch_pending = false;
				lock.unlock();
				switch_audio_track();
				eof = false;
				continue;
			}
			if (s.device_switch_pending) {
				s.device_switch_pending = false;
				lock.unlock();
				switch_video_device();
				eof = false;
				continue;
			}
			if (s.seek_pending) {
				// Let the previous scrub show a frame first, or scrubbing would show nothing
				scrub_waiting = s.seek_kind == seek_mode::fast && last_seek_fast && s.has_video && s.shown_serial != last_seek_serial &&
					clock_time() - last_seek_time < scrub_wait;
				if (!scrub_waiting) {
					double target = s.seek_target;
					seek_mode mode = s.seek_kind;
					s.seek_pending = false;
					s.seek_running = true;
					lock.unlock();
					do_seek(target, mode);
					lock.lock();
					s.seek_running = false;
					lock.unlock();
					eof = false;
					last_seek_time = clock_time();
					last_seek_serial = s.video_serial;
					last_seek_fast = mode == seek_mode::fast;
					continue;
				}
			}
		}

		// Wait while the queues are full or the file has ended
		bool full = m_video_packets.bytes() + m_audio_packets.bytes() > max_queue_bytes ||
			(has_enough_packets(m_video_packets, m_video_stream) && has_enough_packets(m_audio_packets, m_audio_stream));
		if (full || eof) {
			std::unique_lock lock(s.request_mutex);
			s.request_cv.wait_for(lock, std::chrono::milliseconds(10), [&] {
				return s.abort || s.audio_switch_pending || s.device_switch_pending || (s.seek_pending && !scrub_waiting);
			});
			continue;
		}

		int ret = av_read_frame(ic, pkt.get());
		if (ret < 0) {
			if (s.abort)
				break;
			if (ret == AVERROR(EAGAIN))
				continue;
			if (ret == AVERROR_EOF && m_host.repeat() && loop_to_start())
				continue;
			// At the end of the file or a read error, the decoders drain
			if (m_video_stream)
				m_video_packets.put_end(m_video_stream->index);
			if (m_audio_stream)
				m_audio_packets.put_end(m_audio_stream->index);
			eof = true;
			continue;
		}

		bool video = m_video_stream && pkt->stream_index == m_video_stream->index && !av::is_attached_picture(m_video_stream);
		bool audio = m_audio_stream && pkt->stream_index == m_audio_stream->index;
		if (!video && !audio) {
			av_packet_unref(pkt.get());
			continue;
		}

		// The pass length for repeat comes from the file's own timestamps
		AVRational time_base = ic->streams[pkt->stream_index]->time_base;
		if (pkt->pts != AV_NOPTS_VALUE) {
			double end = double(pkt->pts + pkt->duration) * av_q2d(time_base);
			if (std::isnan(m_read_end) || end > m_read_end)
				m_read_end = end;
		}
		if (audio && m_skip_priming) {
			// The encoder's priming samples at the start of the audio are skipped when the file
			// opens. MP4 marks the first packet after a seek to the start for skipping again.
			// Matroska and other formats don't, and without this mark every loop would play
			// the priming.
			m_skip_priming = false;
			int padding = ic->streams[pkt->stream_index]->codecpar->initial_padding;
			if (padding > 0 && !av_packet_get_side_data(pkt.get(), AV_PKT_DATA_SKIP_SAMPLES, nullptr)) {
				if (uint8_t* skip = av_packet_new_side_data(pkt.get(), AV_PKT_DATA_SKIP_SAMPLES, 10)) {
					AV_WL32(skip, uint32_t(padding));
					AV_WL32(skip + 4, 0);
					skip[8] = 0;
					skip[9] = 0;
				}
			}
		}
		if (m_loop_offset > 0) {
			int64_t shift = av_rescale_q(std::llround(m_loop_offset * AV_TIME_BASE), AV_TIME_BASE_Q, time_base);
			if (pkt->pts != AV_NOPTS_VALUE)
				pkt->pts += shift;
			if (pkt->dts != AV_NOPTS_VALUE)
				pkt->dts += shift;
		}
		(video ? m_video_packets : m_audio_packets).put(pkt.get());
	}
}

void ffmpeg_source::queue_attached_picture() {
	AVStream* st = m_video_stream;
	if (!av::is_attached_picture(st))
		return;
	av::packet_ptr pkt(av_packet_alloc());
	if (av_packet_ref(pkt.get(), &st->attached_pic) >= 0)
		m_video_packets.put(pkt.get());
	m_video_packets.put_end(st->index);
}

bool ffmpeg_source::loop_to_start() {
	session& s = m_session;
	double length = m_read_end - s.start_time;
	if (!(length > 0))
		return false;
	int64_t start = m_format->start_time != AV_NOPTS_VALUE ? m_format->start_time : 0;
	if (avformat_seek_file(m_format.get(), -1, INT64_MIN, start, start, 0) < 0)
		return false;

	// Nothing is flushed, so the decoders and the audio device carry on into the next pass. The audio
	// decoder restarts, because codecs such as Vorbis blend each packet with the one before, which
	// would blend the file's end into its start. Video codecs start over at the keyframe.
	s.loop_length = length;
	m_loop_offset += length;
	m_skip_priming = true;
	if (m_audio_stream)
		m_audio_packets.put_restart(m_audio_stream->index);

	// Repeat turned off while this pass was being set up, before the player could tell where the
	// media ends, since it had not looped yet
	if (!m_host.repeat())
		s.end_media_at(s.start_time + m_loop_offset);
	return true;
}

void ffmpeg_source::do_seek(double target, seek_mode mode) {
	session& s = m_session;
	AVFormatContext* ic = m_format.get();
	double target_time = target + s.start_time;
	int64_t ts = std::llround(target_time * AV_TIME_BASE);

	// The keyframe at or before the target, else the nearest one
	int ret = avformat_seek_file(ic, -1, INT64_MIN, ts, ts, 0);
	if (ret < 0)
		ret = avformat_seek_file(ic, -1, INT64_MIN, ts, INT64_MAX, 0);
	if (ret < 0)
		return;

	s.drop_before = mode == seek_mode::exact ? target_time : target_time - fast_seek_window;
	s.last_seek_target = target;
	m_loop_offset = 0;
	m_video_packets.flush();
	m_audio_packets.flush();
	queue_attached_picture();
	if (m_audio_stream)
		m_host.flush_audio_output();
	if (s.ended.exchange(false))
		m_host.notify();
	m_host.wake_presenter();
}

}
