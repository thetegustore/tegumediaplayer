#include "ffmpeg/media_file.hpp"

#include "ffmpeg/codec.hpp"
#include "ffmpeg/describe.hpp"
#include "util/utf8.hpp"

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tegu::ffmpeg_plugin {

namespace {

// How often the player hears how playback goes
constexpr uint64_t statistics_interval_ms = 500;

// A frame within this of where the video was given up to counts as given, as the times of frames
// aren't exact
constexpr double resume_tolerance = 0.001;

// Video frames the worker decodes ahead of read_video, as many as the player's queue of frames holds
constexpr size_t decoded_ahead = 3;

// Audio packets the worker keeps read ahead at least
constexpr size_t audio_read_ahead = 25;

// The device the GPU decodes on, which the worker's decoder and the calls' copies use from their two
// threads, so its context takes a lock for each use
ID3D11Device* gpu_device(const tegu::host& host, const options& settings) {
	auto* device = settings.hardware_decoding ? static_cast<ID3D11Device*>(host.d3d11_device()) : nullptr;
	Microsoft::WRL::ComPtr<ID3D11Multithread> multithread;
	if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&multithread))))
		multithread->SetMultithreadProtected(TRUE);
	return device;
}

// The speaker of each channel. FFmpeg's channel numbers are the player's speaker numbers, and the
// numbers FFmpeg has that name no speaker, such as unknown, unused and ambisonic channels, are
// unknown to the player.
std::vector<tegu_speaker> speakers_of(const AVChannelLayout& layout) {
	std::vector<tegu_speaker> speakers;
	for (int i = 0; i < layout.nb_channels; i++) {
		int channel = av_channel_layout_channel_from_index(&layout, unsigned(i));
		bool named = (channel >= AV_CHAN_FRONT_LEFT && channel <= AV_CHAN_TOP_BACK_RIGHT) || (channel >= AV_CHAN_STEREO_LEFT && channel <= AV_CHAN_TOP_SURROUND_RIGHT) || channel == AV_CHAN_BINAURAL_LEFT || channel == AV_CHAN_BINAURAL_RIGHT;
		speakers.push_back(named ? tegu_speaker(channel) : TEGU_SPEAKER_UNKNOWN);
	}
	return speakers;
}

}

media_file::~media_file() {
	if (m_worker.joinable()) {
		{
			std::lock_guard lock(m_mutex);
			m_stop = true;
		}
		m_changed.notify_all();
		m_worker.join();
	}
	av_channel_layout_uninit(&m_audio_layout);
}

std::unique_ptr<media_file> media_file::open(const tegu::host& host, const char* path, tegu_media& media, std::string& error) {
	std::unique_ptr<media_file> f(new media_file(host));
	f->m_path = path;
	AVFormatContext* ic = nullptr;
	if (int ret = avformat_open_input(&ic, path, nullptr, nullptr); ret < 0) {
		error = av::error_string(ret);
		return nullptr;
	}
	f->m_format.reset(ic);
	if (int ret = avformat_find_stream_info(ic, nullptr); ret < 0) {
		error = av::error_string(ret);
		return nullptr;
	}
	f->m_start_time = ic->start_time != AV_NOPTS_VALUE ? double(ic->start_time) / AV_TIME_BASE : 0;

	// Only the streams in use are read
	for (unsigned i = 0; i < ic->nb_streams; i++) {
		ic->streams[i]->discard = AVDISCARD_ALL;
		if (ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
			f->m_audio_tracks.push_back(int(i));
	}

	// The video that plays, which a cover picture isn't
	int video_index = av_find_best_stream(ic, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
	if (video_index >= 0 && av::is_attached_picture(ic->streams[video_index])) {
		video_index = -1;
		for (unsigned i = 0; i < ic->nb_streams && video_index < 0; i++) {
			if (ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !av::is_attached_picture(ic->streams[i]))
				video_index = int(i);
		}
	}
	int audio_index = av_find_best_stream(ic, AVMEDIA_TYPE_AUDIO, -1, video_index, nullptr, 0);

	std::string audio_error;
	std::string video_error;
	if (audio_index >= 0 && f->open_audio(audio_index, audio_error)) {
		f->m_loop = find_loop_points(ic, ic->streams[audio_index], std::filesystem::path(from_utf8(path)));
		f->m_loop_stream = audio_index;
	}
	if (video_index >= 0)
		f->open_video(video_index, video_error);
	if (!f->m_audio && !f->m_video) {
		error = !video_error.empty() ? video_error : !audio_error.empty() ? audio_error : "the file has no audio or video";
		return nullptr;
	}

	media.duration = ic->duration != AV_NOPTS_VALUE ? double(ic->duration) / AV_TIME_BASE : -1;
	if (f->m_audio) {
		const AVChannelLayout& layout = f->m_audio_layout;
		media.sample_rate = f->m_audio_rate;
		media.channels = layout.nb_channels;
		if (int order = av_channel_layout_ambisonic_order(&layout); order >= 1) {
			media.ambisonic.order = uint32_t(order);
			media.ambisonic.ordering = TEGU_AMBISONIC_ORDER_ACN;
			media.ambisonic.normalization = TEGU_AMBISONIC_NORM_SN3D;
			int ambi_channels = (order + 1) * (order + 1);
			if (layout.nb_channels == ambi_channels + 2 &&
				av_channel_layout_channel_from_index(&layout, unsigned(ambi_channels)) == AV_CHAN_FRONT_LEFT &&
				av_channel_layout_channel_from_index(&layout, unsigned(ambi_channels + 1)) == AV_CHAN_FRONT_RIGHT)
				media.ambisonic.extra_stereo = 1;
		} else {
			f->m_speakers = speakers_of(layout);
			media.speakers = f->m_speakers.data();
		}
		media.audio_track_count = int(f->m_audio_tracks.size());
		media.audio_track = int(std::find(f->m_audio_tracks.begin(), f->m_audio_tracks.end(), audio_index) - f->m_audio_tracks.begin());
	}
	if (f->m_video) {
		const AVFrame* frame = f->m_frame.get();
		AVStream* st = f->m_video_stream;
		media.width = frame->width;
		media.height = frame->height;
		media.video_format = f->m_output->format();
		media.color = {uint8_t(frame->color_primaries), uint8_t(frame->color_trc), uint8_t(frame->colorspace), uint8_t(frame->color_range == AVCOL_RANGE_JPEG ? 1 : 0)};
		AVRational rate = av_guess_frame_rate(ic, st, nullptr);
		media.frame_rate = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0;
		media.rotation = av::stream_rotation(st);
		AVRational pixel_aspect = av_guess_sample_aspect_ratio(ic, st, f->m_frame.get());
		media.pixel_aspect = pixel_aspect.num > 0 && pixel_aspect.den > 0 ? av_q2d(pixel_aspect) : 0;
		media.video_stream = st->index;
	}
	describe(host, ic, f->m_audio_tracks);
	f->m_worker = std::thread([file = f.get()] { file->worker_main(); });
	return f;
}

bool media_file::open_audio(int stream_index, std::string& error) {
	AVStream* st = m_format->streams[stream_index];
	av::codec_context_ptr ctx = open_codec(st, nullptr, 0, settings().compress_dynamic_range, error);
	if (!ctx)
		return false;

	// The track that opens first sets the rate and the channels the audio converts to
	if (m_audio_rate == 0) {
		if (ctx->sample_rate <= 0 || ctx->ch_layout.nb_channels <= 0) {
			error = "the audio has no sample rate or channels";
			return false;
		}
		m_audio_rate = ctx->sample_rate;
		if (ctx->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
			av_channel_layout_default(&m_audio_layout, ctx->ch_layout.nb_channels);
		else
			av_channel_layout_copy(&m_audio_layout, &ctx->ch_layout);
	}
	st->discard = AVDISCARD_DEFAULT;
	m_audio_stream = st;
	m_audio = std::make_unique<packet_decoder>(std::move(ctx));
	m_converter.reset();
	return true;
}

bool media_file::open_video(int stream_index, std::string& error) {
	AVStream* st = m_format->streams[stream_index];
	ID3D11Device* device = gpu_device(m_host, settings());
	av::codec_context_ptr ctx = open_codec(st, device, int(decoded_ahead), false, error);
	if (!ctx)
		return false;
	st->discard = AVDISCARD_DEFAULT;
	m_video_stream = st;
	m_video = std::make_unique<packet_decoder>(std::move(ctx));
	m_gpu = device != nullptr;
	AVRational rate = av_guess_frame_rate(m_format.get(), st, nullptr);
	m_nominal_duration = rate.num > 0 && rate.den > 0 ? av_q2d(av_inv_q(rate)) : 0;

	auto give_up = [&](const char* reason) {
		error = reason;
		st->discard = AVDISCARD_ALL;
		m_video_stream = nullptr;
		m_video.reset();
		return false;
	};

	// The first frame says what the video decodes to
	if (!decode_video())
		return give_up("the video can't be decoded");
	if (m_frame->format == AV_PIX_FMT_D3D11) {
		auto* frames = reinterpret_cast<const AVHWFramesContext*>(m_frame->hw_frames_ctx->data);
		m_output = video_output::for_gpu(frames->sw_format, m_frame->width, m_frame->height);
	}

	// When the player's textures can't take what the GPU decodes, or the GPU can't decode the stream
	// and FFmpeg fell back to software on one thread, the video decodes from the start again in
	// software on every thread. A file that can't seek goes on as it is.
	if (!m_output && m_gpu && seek_to(0)) {
		if (av::codec_context_ptr software = open_codec(st, nullptr, 0, false, error)) {
			m_video->replace(std::move(software));
			m_gpu = false;
		}
		if (!decode_video())
			return give_up("the video can't be decoded");
	}
	if (!m_output) {
		if (m_frame->format == AV_PIX_FMT_D3D11)
			return give_up("the video decodes on the graphics card in a format the player can't show");
		m_output = video_output::for_memory(AVPixelFormat(m_frame->format), m_frame->width, m_frame->height);
	}
	m_frame_waiting = true;
	return true;
}

bool media_file::decode_video() {
	for (;;) {
		switch (m_video->receive(m_frame.get())) {
		case packet_decoder::result::frame:
			return true;
		case packet_decoder::result::end:
			return false;
		case packet_decoder::result::needs_packet:
			if (m_ended)
				return false;
			read_packet();
			break;
		}
	}
}

bool media_file::wants_video() const {
	return m_video && !m_video_done && m_decoded.size() < decoded_ahead;
}

bool media_file::wants_audio_packets() const {
	return m_audio && !m_ended && m_audio->waiting() < audio_read_ahead;
}

bool media_file::wants_loop_start() const {
	return m_repeat && loops_between_points() && (!m_loop_reader || (!m_loop_reader->ready() && !m_loop_reader->failed()));
}

void media_file::set_repeat(bool on) {
	m_repeat = on;
	m_changed.notify_all(); // the worker gets the loop's start ready
}

// The worker keeps packets read ahead for the audio, and decodes video while fewer frames than
// decoded_ahead wait. It reads for the audio first, which is
// quick, so read_audio rarely waits. It decodes without the lock, so the calls go on meanwhile.
void media_file::worker_main() {
	av::frame_ptr frame(av_frame_alloc());
	std::unique_lock lock(m_mutex);
	for (;;) {
		m_changed.wait(lock, [&] { return m_stop || m_pause_requested || wants_video() || wants_audio_packets() || wants_loop_start(); });
		if (m_stop)
			return;
		if (m_pause_requested) {
			m_worker_paused = true;
			m_changed.notify_all();
			m_changed.wait(lock, [&] { return m_stop || !m_pause_requested; });
			m_worker_paused = false;
			continue;
		}
		if (wants_audio_packets()) {
			read_packet();
			m_changed.notify_all();
			continue;
		}

		// The loop's start, a little at a time, which nothing else waits for until the loop's end
		if (!wants_video() && wants_loop_start()) {
			if (!m_loop_reader)
				m_loop_reader = std::make_unique<loop_start_reader>(m_path, m_loop_stream, m_loop->start, m_audio_layout, m_audio_rate, settings().compress_dynamic_range);
			loop_start_reader* reader = m_loop_reader.get();
			lock.unlock();
			reader->step();
			lock.lock();
			continue;
		}
		if (!wants_video())
			continue;

		lock.unlock();
		packet_decoder::result result = m_video->receive(frame.get());
		lock.lock();
		switch (result) {
		case packet_decoder::result::frame:
			m_decoded.push_back(std::move(frame));
			frame.reset(av_frame_alloc());
			break;
		case packet_decoder::result::end:
			m_video_done = true;
			break;
		case packet_decoder::result::needs_packet:
			if (m_ended)
				m_video_done = true;
			else
				read_packet();
			break;
		}
		m_changed.notify_all();
	}
}

bool media_file::take_decoded() {
	std::unique_lock lock(m_mutex);
	m_changed.wait(lock, [&] { return !m_decoded.empty() || m_video_done; });
	if (m_decoded.empty())
		return false;
	av_frame_move_ref(m_frame.get(), m_decoded.front().get());
	m_decoded.pop_front();
	m_changed.notify_all();
	return true;
}

void media_file::pause_worker() {
	std::unique_lock lock(m_mutex);
	m_pause_requested = true;
	m_changed.notify_all();
	m_changed.wait(lock, [&] { return m_worker_paused; });
}

void media_file::resume_worker() {
	{
		std::lock_guard lock(m_mutex);
		m_pause_requested = false;
	}
	m_changed.notify_all();
}

bool media_file::read_packet() {
	if (m_ended)
		return false;
	AVPacket* pkt = m_packet.get();
	int ret = av_read_frame(m_format.get(), pkt);
	if (ret == AVERROR(EAGAIN))
		return true;
	if (ret < 0) {
		// A loop between loop points goes back in read_audio, at the decoder's end
		if (m_repeat && !loops_between_points() && m_read_this_pass && loop_to_start())
			return true;
		m_ended = true;
		if (m_audio)
			m_audio->put_end();
		if (m_video)
			m_video->put_end();
		return false;
	}
	m_read_this_pass = true;

	if (m_audio_stream && pkt->stream_index == m_audio_stream->index) {
		// The encoder's priming samples at the start of the audio are skipped when the file opens. MP4
		// marks the first packet after a seek to the start for skipping again. Matroska and other
		// formats don't, and without this mark every loop would play the priming.
		if (m_skip_priming) {
			m_skip_priming = false;
			int padding = m_audio_stream->codecpar->initial_padding;
			if (padding > 0 && !av_packet_get_side_data(pkt, AV_PKT_DATA_SKIP_SAMPLES, nullptr)) {
				if (uint8_t* skip = av_packet_new_side_data(pkt, AV_PKT_DATA_SKIP_SAMPLES, 10)) {
					AV_WL32(skip, uint32_t(padding));
					AV_WL32(skip + 4, 0);
					skip[8] = 0;
					skip[9] = 0;
				}
			}
		}
		m_audio->put(pkt);
	} else if (m_video_stream && pkt->stream_index == m_video_stream->index) {
		m_video->put(pkt);
	} else {
		av_packet_unref(pkt);
	}
	return true;
}

// The decoders give what they hold and then start over, so the next pass follows without a gap.
// Its times start from the beginning again, which the player turns into rising times.
bool media_file::loop_to_start() {
	AVFormatContext* ic = m_format.get();
	int64_t start = ic->start_time != AV_NOPTS_VALUE ? ic->start_time : 0;
	if (avformat_seek_file(ic, -1, INT64_MIN, start, start, 0) < 0)
		return false;
	if (m_audio)
		m_audio->put_restart();
	if (m_video)
		m_video->put_restart();
	m_skip_priming = true;
	m_read_this_pass = false;
	return true;
}

bool media_file::loops_between_points() const {
	return m_loop && !m_video && m_audio_stream && m_audio_stream->index == m_loop_stream;
}

bool media_file::jump_to_loop_start() {
	m_at_loop_end = false;
	pause_worker();

	// The worker has usually made the loop's start ready, and else it is made ready here
	if (!m_loop_reader)
		m_loop_reader = std::make_unique<loop_start_reader>(m_path, m_loop_stream, m_loop->start, m_audio_layout, m_audio_rate, settings().compress_dynamic_range);
	while (m_loop_reader->step()) {
	}
	bool ready = m_loop_reader->ready();
	if (ready) {
		loop_start_reader::parts parts = m_loop_reader->take();
		m_format = std::move(parts.format);
		m_audio_stream = parts.stream;
		m_audio = std::move(parts.decoder);
		m_converter = std::move(parts.converter);
		m_carry = std::move(parts.first);
		m_carry_time = double(m_loop->start) / m_audio_rate;
		m_audio_position = m_loop->start;
		m_ended = false;
		m_read_this_pass = true;
		m_skip_priming = false;
		m_audio_drop_before = NAN;
	} else {
		m_loop.reset(); // the file loops as a whole from now on, after what came past the loop's end
	}
	m_loop_reader.reset();
	resume_worker();
	return ready;
}

int media_file::read_audio(tegu_audio_block& block) {
	if (!m_audio)
		return TEGU_RESULT_END;
	bool looping = m_repeat && loops_between_points();
	size_t channels = size_t(m_audio_layout.nb_channels);

	// The last block ended at the loop's end. The loop starts again, or, when repeat turned off
	// meanwhile, the audio goes on with what came after the loop's end.
	if (m_at_loop_end) {
		m_at_loop_end = false;
		if (looping)
			jump_to_loop_start();
	}

	AVFrame* frame = m_audio_frame.get();
	for (;;) {
		double pts = NAN;
		int frames = 0;
		if (!m_carry.empty()) {
			m_samples.swap(m_carry);
			m_carry.clear();
			frames = int(m_samples.size() / channels);
			pts = m_carry_time;
		} else {
			switch (m_audio->receive(frame)) {
			case packet_decoder::result::end:
				if (looping && jump_to_loop_start())
					continue;
				return TEGU_RESULT_END;
			case packet_decoder::result::needs_packet: {
				// The worker reads packets until one comes for the audio, or the file ends
				std::unique_lock lock(m_mutex);
				if (m_ended && m_audio->waiting() == 0)
					return TEGU_RESULT_END;
				m_changed.notify_all();
				m_changed.wait(lock, [&] { return m_audio->waiting() > 0 || m_ended; });
				continue;
			}
			case packet_decoder::result::frame:
				break;
			}

			pts = frame->best_effort_timestamp != AV_NOPTS_VALUE ? media_time(frame->best_effort_timestamp, m_audio_stream->time_base) : m_audio_next;
			if (std::isnan(pts))
				pts = 0;

			// After an exact seek, whole blocks that end before the target go here. The player cuts
			// the block that holds the target.
			if (!std::isnan(m_audio_drop_before)) {
				double length = frame->sample_rate > 0 ? double(frame->nb_samples) / frame->sample_rate : 0;
				if (pts + length <= m_audio_drop_before) {
					av_frame_unref(frame);
					continue;
				}
				m_audio_drop_before = NAN;
			}
			frames = m_converter.convert(frame, m_audio_layout, m_audio_rate, m_samples);
			av_frame_unref(frame);

			// After the video decoder opened again, the audio the player has already is passed over
			if (!std::isnan(m_audio_resume) && frames > 0) {
				double end = pts + double(frames) / m_audio_rate;
				if (end <= m_audio_resume)
					continue;
				int skip = std::clamp(int(std::lround((m_audio_resume - pts) * m_audio_rate)), 0, frames);
				m_samples.erase(m_samples.begin(), m_samples.begin() + ptrdiff_t(size_t(skip) * channels));
				frames -= skip;
				pts += double(skip) / m_audio_rate;
				m_audio_resume = NAN;
			}
			if (frames <= 0)
				continue;

			// After a seek, the first block's timestamp says where the count goes on from
			if (m_audio_position < 0)
				m_audio_position = std::llround(pts * m_audio_rate);
		}

		// A file with loop points counts its samples, which timestamps don't do to the sample for
		// every codec. The block that crosses the loop's end ends there, and keeps what comes after
		// it.
		if (loops_between_points())
			pts = double(m_audio_position) / m_audio_rate;
		if (looping) {
			if (m_audio_position >= m_loop->end) {
				if (jump_to_loop_start())
					continue;
			} else if (m_audio_position + frames > m_loop->end) {
				int keep = int(m_loop->end - m_audio_position);
				m_carry.assign(m_samples.begin() + ptrdiff_t(size_t(keep) * channels), m_samples.begin() + ptrdiff_t(size_t(frames) * channels));
				m_carry_time = pts + double(keep) / m_audio_rate;
				frames = keep;
				m_at_loop_end = true;
			}
		}

		m_audio_position += frames;
		m_audio_next = pts + double(frames) / m_audio_rate;
		block.samples = m_samples.data();
		block.frames = uint32_t(frames);
		block.time = pts;
		post_statistics();
		return TEGU_RESULT_OK;
	}
}

int media_file::read_video(tegu_video_frame& out) {
	if (!m_video)
		return TEGU_RESULT_END;
	AVRational time_base = m_video_stream->time_base;
	for (;;) {
		AVFrame* frame = m_frame.get(); // a skip swaps the frame out
		double pts = NAN;
		double duration = 0;
		if (m_frame_waiting || take_decoded()) {
			pts = frame->best_effort_timestamp != AV_NOPTS_VALUE ? media_time(frame->best_effort_timestamp, time_base) : m_video_next;
			if (std::isnan(pts))
				pts = 0;
			duration = frame->duration > 0 ? double(frame->duration) * av_q2d(time_base) : m_nominal_duration;
		} else if (m_seek_skip.has_held()) {
			// The target of the exact seek was past the last frame, which shows instead
			pts = m_seek_skip.held_pts();
			duration = m_seek_skip.held_duration();
			std::swap(m_frame, m_seek_skip.held());
			frame = m_frame.get();
			m_seek_skip.restart(NAN);
		} else {
			return TEGU_RESULT_END;
		}
		m_frame_waiting = false;

		// After an exact seek, frames that end before the target go here
		if (m_seek_skip.skip(m_frame, pts, duration)) {
			m_video_skipped++;
			continue;
		}

		// After the video decoder opened again, the frames the player has already are passed over
		if (!std::isnan(m_video_resume)) {
			if (pts < m_video_resume - resume_tolerance) {
				m_video_skipped++;
				av_frame_unref(frame);
				continue;
			}
			m_video_resume = NAN;
		}

		m_frames_on_gpu = frame->format == AV_PIX_FMT_D3D11;
		AVPixelFormat format = m_frames_on_gpu ? reinterpret_cast<const AVHWFramesContext*>(frame->hw_frames_ctx->data)->sw_format : AVPixelFormat(frame->format);
		if (const char* name = av_get_pix_fmt_name(format))
			m_pixel_format = name;
		post_frame_info(frame);
		bool delivered = m_output->deliver(frame, out);
		av_frame_unref(frame);
		if (!delivered)
			return TEGU_RESULT_ERROR;

		out.time = pts;
		out.duration = duration;
		m_video_next = pts + duration;
		post_statistics();
		return TEGU_RESULT_OK;
	}
}

bool media_file::seek_to(double seconds) {
	AVFormatContext* ic = m_format.get();
	int64_t ts = std::llround((seconds + m_start_time) * AV_TIME_BASE);

	// The keyframe at or before the time, else the nearest one
	int ret = avformat_seek_file(ic, -1, INT64_MIN, ts, ts, 0);
	if (ret < 0)
		ret = avformat_seek_file(ic, -1, INT64_MIN, ts, INT64_MAX, 0);
	if (ret < 0)
		return false;

	if (m_audio)
		m_audio->flush();
	if (m_video)
		m_video->flush();
	m_converter.reset();
	m_audio_position = -1;
	m_carry.clear();
	m_at_loop_end = false;
	m_decoded.clear();
	m_video_done = false;
	av_frame_unref(m_frame.get());
	m_frame_waiting = false;
	m_ended = false;
	m_read_this_pass = false;
	m_skip_priming = false;
	m_audio_next = NAN;
	m_video_next = NAN;
	m_audio_resume = NAN;
	m_video_resume = NAN;
	m_audio_drop_before = NAN;
	m_seek_skip.restart(NAN);
	return true;
}

int media_file::seek(double seconds) {
	bool fast = m_fast_seek;
	m_fast_seek = false;
	pause_worker();
	bool sought = seek_to(seconds);
	if (sought && !fast) {
		m_seek_skip.restart(seconds);
		m_audio_drop_before = seconds;
	}
	resume_worker();
	return sought ? TEGU_RESULT_OK : TEGU_RESULT_ERROR;
}

int media_file::select_audio_track(int index) {
	if (index < 0 || size_t(index) >= m_audio_tracks.size())
		return TEGU_RESULT_ERROR;
	if (m_audio_stream && m_audio_stream->index == m_audio_tracks[size_t(index)])
		return TEGU_RESULT_OK;

	// The player seeks next, which reads the new track's packets from where it plays
	pause_worker();
	if (m_audio_stream)
		m_audio_stream->discard = AVDISCARD_ALL;
	m_audio_stream = nullptr;
	m_audio.reset();
	std::string error;
	bool opened = open_audio(m_audio_tracks[size_t(index)], error);
	m_audio_next = NAN;
	resume_worker();
	return opened ? TEGU_RESULT_OK : TEGU_RESULT_ERROR;
}

void media_file::settings_changed() {
	if (m_audio && has_range_compression(m_audio_stream->codecpar->codec_id))
		reopen_audio();

	// Video in memory stays there until the next file, as only the player's textures take frames
	// from the GPU decoder
	if (!m_video || !m_output || !m_output->format().gpu)
		return;
	bool gpu = gpu_device(m_host, settings()) != nullptr;
	if (gpu != m_gpu)
		reopen_video();
}

void media_file::reopen_audio() {
	// AC-3 frames decode on their own, so a new decoder takes over at the next packet. Only the
	// overlap with the frame before is lost.
	pause_worker();
	double scale = 0;
	bool compressed = av_opt_get_double(m_audio->context()->priv_data, "drc_scale", 0, &scale) >= 0 && scale > 0;
	if (compressed != settings().compress_dynamic_range) {
		std::string error;
		if (av::codec_context_ptr ctx = open_codec(m_audio_stream, nullptr, 0, settings().compress_dynamic_range, error))
			m_audio->replace(std::move(ctx));
	}
	resume_worker();
}

void media_file::reopen_video() {
	ID3D11Device* device = gpu_device(m_host, settings());
	std::string error;
	av::codec_context_ptr ctx = open_codec(m_video_stream, device, int(decoded_ahead), false, error);
	if (!ctx)
		return;

	// The decoder starts at a keyframe, so the file seeks back to where both streams were given up to
	double video_given = m_video_next;
	double audio_given = m_audio_next;
	double from = std::isnan(video_given) ? (std::isnan(audio_given) ? 0 : audio_given) : std::isnan(audio_given) ? video_given : std::min(video_given, audio_given);
	pause_worker();
	if (seek_to(from)) {
		m_video->replace(std::move(ctx));
		m_gpu = device != nullptr;
		m_video_resume = video_given;
		m_audio_resume = audio_given;
		m_audio_next = audio_given;
		m_video_next = video_given;
	}
	resume_worker();
}

double media_file::media_time(int64_t timestamp, AVRational time_base) const {
	return double(timestamp) * av_q2d(time_base) - m_start_time;
}

void media_file::post_frame_info(const AVFrame* frame) {
	// Compared byte for byte with what was posted, padding included
	tegu_frame_info info;
	std::memset(&info, 0, sizeof(info));
	info.chroma_location = frame->chroma_location; // FFmpeg numbers them as H.273 does, plus 1
	if (const AVFrameSideData* sd = av_frame_get_side_data(frame, AV_FRAME_DATA_MASTERING_DISPLAY_METADATA)) {
		auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(sd->data);
		if (m->has_primaries && m->has_luminance) {
			info.has_mastering = 1;
			double* points[] = {info.mastering.red, info.mastering.green, info.mastering.blue};
			for (int i = 0; i < 3; i++) {
				points[i][0] = av_q2d(m->display_primaries[i][0]);
				points[i][1] = av_q2d(m->display_primaries[i][1]);
			}
			info.mastering.white[0] = av_q2d(m->white_point[0]);
			info.mastering.white[1] = av_q2d(m->white_point[1]);
			info.mastering.min_luminance = av_q2d(m->min_luminance);
			info.mastering.max_luminance = av_q2d(m->max_luminance);
		}
	}
	if (const AVFrameSideData* sd = av_frame_get_side_data(frame, AV_FRAME_DATA_CONTENT_LIGHT_LEVEL)) {
		auto* light = reinterpret_cast<const AVContentLightMetadata*>(sd->data);
		info.has_content_light = 1;
		info.max_cll = light->MaxCLL;
		info.max_fall = light->MaxFALL;
	}
	if (std::memcmp(&info, &m_frame_info, sizeof(info)) != 0) {
		m_frame_info = info;
		m_host.frame_info(info);
	}
}

void media_file::post_statistics() {
	uint64_t now = GetTickCount64();
	if (now - m_statistics_at < statistics_interval_ms)
		return;
	m_statistics_at = now;
	tegu::playback_counts counts;
	if (m_format->pb)
		counts.bytes_read = m_format->pb->bytes_read;
	if (m_video) {
		counts.video_skipped = m_video_skipped;
		counts.pixel_format = m_pixel_format;
		counts.gpu_decoding = m_frames_on_gpu;
	}
	m_host.statistics(counts);
}

}
