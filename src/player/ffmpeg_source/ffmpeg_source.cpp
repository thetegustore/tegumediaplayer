// Opening the file's streams, and switching the decoders when the audio track or the video's
// decoding device changes

#include "player/ffmpeg_source/ffmpeg_source.hpp"

#include "player/ffmpeg_source/describe_media.hpp"
#include "player/folder_cover.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <cstring>

namespace tegu {

namespace {

int interrupt_callback(void* opaque) {
	return static_cast<session*>(opaque)->abort ? 1 : 0;
}

// The first audio track tagged with the most preferred language, or -1 when none is
int preferred_audio_track(const AVFormatContext* ic, const std::vector<int>& tracks, const std::vector<std::string>& languages) {
	for (const std::string& language : languages) {
		for (int index : tracks) {
			const AVDictionaryEntry* tag = av_dict_get(ic->streams[index]->metadata, "language", nullptr, 0);
			if (tag && _stricmp(tag->value, language.c_str()) == 0)
				return index;
		}
	}
	return -1;
}

}

void ffmpeg_source::abort() {
	m_video_packets.abort();
	m_audio_packets.abort();
}

bool ffmpeg_source::open_streams() {
	session& s = m_session;
	auto fail = [&](std::wstring error) {
		if (s.abort)
			return false;
		{
			std::lock_guard lock(s.info_mutex);
			s.error = std::move(error);
		}
		m_host.notify();
		return false;
	};

	AVFormatContext* ic = avformat_alloc_context();
	ic->interrupt_callback.callback = interrupt_callback;
	ic->interrupt_callback.opaque = &s;
	if (int ret = avformat_open_input(&ic, to_utf8(s.path).c_str(), nullptr, nullptr); ret < 0)
		return fail(from_utf8(av::error_string(ret)));
	m_format.reset(ic);
	if (int ret = avformat_find_stream_info(ic, nullptr); ret < 0)
		return fail(from_utf8(av::error_string(ret)));

	s.start_time = ic->start_time != AV_NOPTS_VALUE ? double(ic->start_time) / AV_TIME_BASE : 0;
	s.duration = ic->duration != AV_NOPTS_VALUE ? double(ic->duration) / AV_TIME_BASE : NAN;
	s.max_frame_duration = (ic->iformat->flags & AVFMT_TS_DISCONT) ? 10.0 : 3600.0;

	// Read only the streams in use
	for (unsigned i = 0; i < ic->nb_streams; i++) {
		ic->streams[i]->discard = AVDISCARD_ALL;
		if (ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
			m_audio_tracks.push_back(int(i));
	}
	s.audio_track_count = int(m_audio_tracks.size());
	int video_index = av_find_best_stream(ic, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
	int audio_index = preferred_audio_track(ic, m_audio_tracks, s.audio_languages);
	if (audio_index < 0)
		audio_index = av_find_best_stream(ic, AVMEDIA_TYPE_AUDIO, -1, video_index, nullptr, 0);

	std::string video_error;
	if (video_index >= 0) {
		AVStream* st = ic->streams[video_index];
		ID3D11Device* device = m_host.hardware_decoding() ? m_host.wait_for_device(s) : nullptr;
		if (s.abort)
			return false;
		if (auto ctx = open_codec(st, device, video_queue_frames + 2, video_error)) {
			st->discard = AVDISCARD_DEFAULT;
			m_video_stream = st;
			m_video_decoder = std::make_unique<decoder>(std::move(ctx), m_video_packets);
			s.video_stream = video_index;
			s.video_is_picture = av::is_attached_picture(st);
			s.rotation = av::stream_rotation(st);
		}
	}
	if (audio_index >= 0)
		open_audio(audio_index);

	if (!m_video_stream && !m_audio_stream)
		return fail(video_error.empty() ? std::wstring(ui_string(str::ffmpeg_source::no_playable_streams)) : from_utf8(video_error));
	media_info info = describe_media(ic);
	add_folder_cover(info, s.playlist);
	s.info = std::make_shared<const media_info>(std::move(info));

	if (m_video_stream) {
		s.has_video = true;
		m_video_thread = std::thread([this] { video_decode_main(); });
		queue_attached_picture();
	}
	s.opened = true;
	m_host.notify();
	return true;
}

bool ffmpeg_source::open_audio(int stream_index) {
	session& s = m_session;
	AVStream* st = m_format->streams[stream_index];
	std::string error;
	auto ctx = open_codec(st, nullptr, 0, error);
	if (!ctx)
		return false;

	st->discard = AVDISCARD_DEFAULT;
	m_audio_stream = st;
	m_audio_decoder = std::make_unique<decoder>(std::move(ctx), m_audio_packets);
	m_audio_packets.start();
	s.audio_frames.start();
	m_audio_thread = std::thread([this] { audio_decode_main(); });
	s.has_audio = true;
	s.audio_stream = stream_index;

	// For each track, since the track that opens first may come from a later switch
	m_host.audio_started(s);

	// "[audio 2/3 jpn]" when there is a choice of tracks
	std::wstring label;
	if (m_audio_tracks.size() > 1) {
		size_t number = 1;
		while (number <= m_audio_tracks.size() && m_audio_tracks[number - 1] != stream_index)
			number++;
		const AVDictionaryEntry* lang = av_dict_get(st->metadata, "language", nullptr, 0);
		label = L" " + (lang ? format_ui_string(str::audio_track::named_label, number, m_audio_tracks.size(), from_utf8(lang->value)) : format_ui_string(str::audio_track::label, number, m_audio_tracks.size()));
	}
	std::lock_guard lock(s.info_mutex);
	s.audio_label = std::move(label);
	return true;
}

void ffmpeg_source::close_audio() {
	session& s = m_session;
	if (!m_audio_stream)
		return;
	m_audio_packets.abort();
	s.audio_frames.abort();
	m_audio_thread.join();

	// The next track's decoder would get this track's packets, and the new serial drops the frames
	// already decoded from them
	m_audio_packets.flush();
	s.has_audio = false;
	s.audio_stream = -1;
	m_audio_stream->discard = AVDISCARD_ALL;
	m_audio_stream = nullptr;
	m_audio_decoder.reset();
}

void ffmpeg_source::switch_audio_track() {
	session& s = m_session;
	if (m_audio_tracks.size() < 2)
		return;

	// The current track, or the first one when none is open
	size_t next = 0;
	for (size_t i = 0; i < m_audio_tracks.size(); i++) {
		if (m_audio_stream && m_audio_tracks[i] == m_audio_stream->index)
			next = (i + 1) % m_audio_tracks.size();
	}

	double t = s.master_time();
	if (std::isnan(t))
		t = s.video_clock.get();
	double position = std::isnan(t) ? s.last_seek_target.load() : s.media_time(t - s.start_time);

	close_audio();
	if (!open_audio(m_audio_tracks[next])) {
		std::lock_guard lock(s.info_mutex);
		s.audio_label = L" " + std::wstring(ui_string(str::audio_track::failed));
	}

	// The new track's packets before the read position were skipped, and a seek reads them again
	if (!std::isnan(position))
		do_seek(position, seek_mode::exact);
	m_host.notify();
}

void ffmpeg_source::switch_video_device() {
	session& s = m_session;
	if (!m_video_stream)
		return;

	// The new decoder shows the frame on screen again
	double position = s.media_time(s.shown_time);
	if (std::isnan(position))
		position = s.last_seek_target;

	m_video_packets.abort();
	s.video_frames.abort();
	m_video_thread.join();

	ID3D11Device* device = m_host.hardware_decoding() ? m_host.wait_for_device(s) : nullptr;
	if (s.abort)
		return;
	std::string error;
	if (av::codec_context_ptr ctx = open_codec(m_video_stream, device, video_queue_frames + 2, error))
		m_video_decoder->replace_context(std::move(ctx));
	m_video_packets.start();
	s.video_frames.start();
	m_video_thread = std::thread([this] { video_decode_main(); });

	do_seek(std::isnan(position) ? 0.0 : position, seek_mode::exact);
}

}
