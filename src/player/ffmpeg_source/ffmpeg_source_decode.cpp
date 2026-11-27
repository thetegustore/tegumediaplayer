// The decoder threads, which turn packets into frames with presentation times

#include "player/ffmpeg_source/ffmpeg_source.hpp"

#include "player/audio_frame_merger.hpp"
#include "player/video_seek_skip.hpp"

#include <string>

namespace tegu {

namespace {

double frame_pts(const AVFrame* frame, AVRational time_base) {
	if (frame->best_effort_timestamp == AV_NOPTS_VALUE)
		return NAN;
	return double(frame->best_effort_timestamp) * av_q2d(time_base);
}

}

void ffmpeg_source::video_decode_main() {
	session& s = m_session;
	AVStream* st = m_video_stream;
	AVRational time_base = st->time_base;
	AVRational frame_rate = av_guess_frame_rate(m_format.get(), st, nullptr);
	double nominal_duration = frame_rate.num && frame_rate.den ? av_q2d(av_inv_q(frame_rate)) : 0;

	av::frame_ptr frame(av_frame_alloc());
	video_seek_skip seek_skip;
	int serial = -1;
	int reopened_serial = -1;

	for (;;) {
		decoder::result r = m_video_decoder->decode(frame.get());
		if (r == decoder::result::aborted)
			break;
		if (r == decoder::result::frame) {
			s.stats.video_decoded++;
			bool gpu = frame->format == AV_PIX_FMT_D3D11 && frame->hw_frames_ctx;
			s.stats.gpu_decoding = gpu;
			s.stats.video_format = gpu ? reinterpret_cast<const AVHWFramesContext*>(frame->hw_frames_ctx->data)->sw_format : frame->format;
		}

		// Frames from before reopening the decoder go, until the seek it asked for takes effect. A
		// failed seek leaves the serial as it was, and decoding carries on from here.
		if (m_video_decoder->serial() == reopened_serial) {
			if (s.video_serial != reopened_serial || s.seek_requested()) {
				av_frame_unref(frame.get());
				continue;
			}
			reopened_serial = -1;
		}

		// The GPU can't decode this stream, and FFmpeg fell back to decoding it in software on one
		// thread. Software decoding gets all threads, from the keyframe before this frame.
		if (r == decoder::result::frame && m_video_decoder->fell_back_to_software()) {
			std::string error;
			if (av::codec_context_ptr ctx = open_codec(st, nullptr, 0, error)) {
				double pts = frame_pts(frame.get(), time_base);
				m_video_decoder->replace_context(std::move(ctx));
				reopened_serial = m_video_decoder->serial();
				m_host.request_seek(s, std::isnan(pts) ? 0.0 : s.media_time(pts - s.start_time), seek_mode::exact);
				av_frame_unref(frame.get());
				continue;
			}
		}

		if (m_video_decoder->serial() != serial) {
			serial = m_video_decoder->serial();
			seek_skip.restart(s.drop_before);
		}

		if (r == decoder::result::end) {
			// When the seek target was past the last frame, the last frame shows instead of nothing
			if (seek_skip.has_held() && !s.video_frames.put(seek_skip.held(), serial, seek_skip.held_pts(), seek_skip.held_duration()))
				break;
			s.video_finished = serial;
			m_host.wake_presenter();
			continue;
		}

		double pts = frame_pts(frame.get(), time_base);
		double duration = frame->duration > 0 ? double(frame->duration) * av_q2d(time_base) : nominal_duration;
		if (seek_skip.skip(frame.get(), pts, duration))
			continue;

		// Past the end that repeat turning off set, the stream is done, though the file goes on
		if (s.past_end(pts)) {
			av_frame_unref(frame.get());
			s.video_finished = serial;
			m_host.wake_presenter();
			continue;
		}

		if (!s.video_frames.put(frame.get(), serial, pts, duration))
			break;
	}
}

void ffmpeg_source::audio_decode_main() {
	session& s = m_session;
	AVRational time_base = m_audio_stream->time_base;
	av::frame_ptr frame(av_frame_alloc());
	audio_frame_merger merger(s.audio_frames, [this] { return m_host.audio_frame_seconds(); });
	int serial = -1;
	double drop_until = NAN;

	for (;;) {
		decoder::result r = m_audio_decoder->decode(frame.get());
		if (r == decoder::result::aborted)
			break;
		if (m_audio_decoder->serial() != serial) {
			serial = m_audio_decoder->serial();
			drop_until = s.drop_before;
		}
		if (r == decoder::result::end) {
			if (!merger.flush())
				break;
			s.audio_finished = serial;
			m_host.wake_presenter();
			continue;
		}
		s.stats.audio_decoded++;

		double pts = frame_pts(frame.get(), time_base);
		double duration = frame->sample_rate > 0 ? double(frame->nb_samples) / frame->sample_rate : 0;

		// After an exact seek, frames that end before the target are dropped here. Some formats
		// seek to the video keyframe, which leaves seconds of audio to skip, and the output
		// callback only sees a few frames per device period. The callback trims the frame that
		// holds the target.
		if (!std::isnan(drop_until) && !std::isnan(pts)) {
			if (pts + duration <= drop_until) {
				av_frame_unref(frame.get());
				continue;
			}
			drop_until = NAN;
		}

		// Past the end that repeat turning off set, the stream is done, though the file goes on
		if (s.past_end(pts)) {
			av_frame_unref(frame.get());
			if (!merger.flush())
				break;
			s.audio_finished = serial;
			m_host.wake_presenter();
			continue;
		}

		if (!merger.put(frame.get(), serial, pts))
			break;
	}
}

}
