#include "export/ffmpeg_pcm_source.hpp"

#include "export/error_text.hpp"
#include "ui_strings.hpp"
#include "util/text_compare.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cstring>

namespace tegu {

namespace {

namespace s = str::ffmpeg_pcm_source;

// Tags that describe the file or its encoding, which a new file has of its own, or that stop being
// true once the audio is encoded again
bool is_technical_tag(std::string_view key) {
	constexpr std::string_view dropped[] = {"major_brand", "minor_version", "compatible_brands", "encoder", "handler_name", "vendor_id", "itunsmpb", "duration", "bps", "number_of_frames", "number_of_bytes"};
	std::string lower = ascii_lowercase(key);
	return lower.starts_with("_statistics") || std::find(std::begin(dropped), std::end(dropped), lower) != std::end(dropped);
}

}

ffmpeg_pcm_source::~ffmpeg_pcm_source() {
	av_channel_layout_uninit(&m_in_layout);
	av_channel_layout_uninit(&m_out_layout);
}

std::unique_ptr<ffmpeg_pcm_source> ffmpeg_pcm_source::open(const std::filesystem::path& path, int stream_index, std::string& error) {
	std::unique_ptr<ffmpeg_pcm_source> source(new ffmpeg_pcm_source);
	if (!source->start(path, stream_index)) {
		error = source->m_error;
		return nullptr;
	}
	return source;
}

bool ffmpeg_pcm_source::start(const std::filesystem::path& path, int stream_index) {
	AVFormatContext* opened = nullptr;
	if (int ret = avformat_open_input(&opened, to_utf8(path.wstring()).c_str(), nullptr, nullptr); ret < 0) {
		m_error = error_text(s::cant_open_file, av::error_string(ret));
		return false;
	}
	m_file.reset(opened);
	if (int ret = avformat_find_stream_info(m_file.get(), nullptr); ret < 0) {
		m_error = error_text(s::cant_open_file, av::error_string(ret));
		return false;
	}

	if (stream_index < 0 || stream_index >= int(m_file->nb_streams) || m_file->streams[stream_index]->codecpar->codec_type != AVMEDIA_TYPE_AUDIO)
		stream_index = av_find_best_stream(m_file.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
	if (stream_index < 0) {
		m_error = to_utf8(ui_string(s::no_audio));
		return false;
	}
	m_stream = stream_index;
	AVStream* stream = m_file->streams[m_stream];
	for (unsigned i = 0; i < m_file->nb_streams; i++)
		m_file->streams[i]->discard = int(i) == m_stream ? AVDISCARD_DEFAULT : AVDISCARD_ALL;

	const AVCodec* decoder = avcodec_find_decoder(stream->codecpar->codec_id);
	if (!decoder) {
		m_error = error_text(s::no_decoder, avcodec_get_name(stream->codecpar->codec_id));
		return false;
	}
	m_codec.reset(avcodec_alloc_context3(decoder));
	if (int ret = avcodec_parameters_to_context(m_codec.get(), stream->codecpar); ret < 0) {
		m_error = error_text(s::cant_start_decoder, av::error_string(ret));
		return false;
	}
	m_codec->pkt_timebase = stream->time_base;
	if (int ret = avcodec_open2(m_codec.get(), decoder, nullptr); ret < 0) {
		m_error = error_text(s::cant_start_decoder, av::error_string(ret));
		return false;
	}

	m_frame.reset(av_frame_alloc());
	m_packet.reset(av_packet_alloc());
	if (m_file->duration != AV_NOPTS_VALUE)
		m_duration = double(m_file->duration) / AV_TIME_BASE;
	else if (stream->duration != AV_NOPTS_VALUE)
		m_duration = double(stream->duration) * av_q2d(stream->time_base);
	read_metadata();

	// The first frame tells what the stream really is, which some files don't say until then
	if (!decode_more()) {
		if (m_error.empty())
			m_error = to_utf8(ui_string(s::no_audio));
		return false;
	}
	return true;
}

void ffmpeg_pcm_source::read_metadata() {
	// Ogg and Opus files keep their tags in the audio stream
	const AVDictionary* tags = m_file->metadata;
	if (av_dict_count(tags) == 0)
		tags = m_file->streams[m_stream]->metadata;
	for (const AVDictionaryEntry* e = nullptr; (e = av_dict_iterate(tags, e));) {
		if (!is_technical_tag(e->key))
			m_metadata.tags.emplace_back(e->key, e->value);
	}

	// The first cover picture of a kind the containers take
	for (unsigned i = 0; i < m_file->nb_streams; i++) {
		const AVStream* st = m_file->streams[i];
		if (!av::is_attached_picture(st) || st->attached_pic.size <= 0)
			continue;
		AVCodecID id = st->codecpar->codec_id;
		if (id != AV_CODEC_ID_PNG && id != AV_CODEC_ID_MJPEG)
			continue;
		export_cover cover;
		cover.kind = id == AV_CODEC_ID_PNG ? export_cover::type::png : export_cover::type::jpeg;
		cover.bytes.assign(st->attached_pic.data, st->attached_pic.data + st->attached_pic.size);
		cover.width = st->codecpar->width;
		cover.height = st->codecpar->height;
		m_metadata.cover = std::move(cover);
		break;
	}
}

// Samples of the frame's format and layout go to the format the stream had at its first frame
bool ffmpeg_pcm_source::configure_converter(const AVFrame& frame) {
	AVChannelLayout layout = {};
	if (frame.ch_layout.order == AV_CHANNEL_ORDER_UNSPEC || av_channel_layout_copy(&layout, &frame.ch_layout) < 0) {
		av_channel_layout_uninit(&layout);
		av_channel_layout_default(&layout, frame.ch_layout.nb_channels);
	}
	if (m_format.sample_rate == 0) {
		m_format.sample_rate = frame.sample_rate;
		m_format.channels = layout.nb_channels;
		m_format.channel_mask = layout.order == AV_CHANNEL_ORDER_NATIVE ? uint32_t(layout.u.mask) : 0;
		av_channel_layout_copy(&m_out_layout, &layout);
	}

	SwrContext* raw = nullptr;
	int ret = swr_alloc_set_opts2(&raw, &m_out_layout, AV_SAMPLE_FMT_FLT, m_format.sample_rate, &layout, AVSampleFormat(frame.format), frame.sample_rate, 0, nullptr);
	m_swr.reset(raw);
	if (ret >= 0)
		ret = swr_init(m_swr.get());
	if (ret < 0) {
		av_channel_layout_uninit(&layout);
		m_error = error_text(s::cant_convert, av::error_string(ret));
		return false;
	}
	m_in_rate = frame.sample_rate;
	m_in_sample_format = frame.format;
	av_channel_layout_uninit(&m_in_layout);
	m_in_layout = layout;
	return true;
}

bool ffmpeg_pcm_source::convert(const AVFrame* frame) {
	if (frame) {
		bool changed = !m_swr || frame->sample_rate != m_in_rate || frame->format != m_in_sample_format || frame->ch_layout.nb_channels != m_in_layout.nb_channels;
		if (changed) {
			// What the converter holds of the stream before comes out first
			if (m_swr && !convert(nullptr))
				return false;
			if (!configure_converter(*frame))
				return false;
		}
	}

	// Without a frame, the converter gives back what it holds
	int in_samples = frame ? frame->nb_samples : 0;
	int capacity = swr_get_out_samples(m_swr.get(), in_samples);
	if (capacity < 0) {
		m_error = error_text(s::cant_convert, av::error_string(capacity));
		return false;
	}
	const size_t channels = size_t(m_format.channels);
	const size_t old_size = m_pending.size();
	m_pending.resize(old_size + size_t(capacity) * channels);
	uint8_t* out[1] = {reinterpret_cast<uint8_t*>(m_pending.data() + old_size)};
	int converted = swr_convert(m_swr.get(), out, capacity, frame ? frame->extended_data : nullptr, in_samples);
	if (converted < 0) {
		m_pending.resize(old_size);
		m_error = error_text(s::cant_convert, av::error_string(converted));
		return false;
	}
	m_pending.resize(old_size + size_t(converted) * channels);
	return true;
}

bool ffmpeg_pcm_source::decode_more() {
	for (;;) {
		int ret = avcodec_receive_frame(m_codec.get(), m_frame.get());
		if (ret >= 0) {
			size_t before = m_pending.size();
			bool converted = convert(m_frame.get());
			av_frame_unref(m_frame.get());
			if (!converted)
				return false;
			if (m_pending.size() > before)
				return true;
			continue;
		}
		if (ret == AVERROR_EOF) {
			if (m_drained)
				return false;
			m_drained = true;
			size_t before = m_pending.size();
			return m_swr && convert(nullptr) && m_pending.size() > before;
		}
		if (ret != AVERROR(EAGAIN)) {
			m_error = error_text(s::cant_decode, av::error_string(ret));
			return false;
		}

		// The decoder wants more
		ret = av_read_frame(m_file.get(), m_packet.get());
		if (ret < 0) {
			if (m_flushed)
				return false;
			m_flushed = true;
			avcodec_send_packet(m_codec.get(), nullptr);
			continue;
		}
		if (m_packet->stream_index == m_stream) {
			// A damaged packet is skipped, and the decoder goes on with the next
			ret = avcodec_send_packet(m_codec.get(), m_packet.get());
			if (ret < 0 && ret != AVERROR_INVALIDDATA && ret != AVERROR(EAGAIN)) {
				av_packet_unref(m_packet.get());
				m_error = error_text(s::cant_decode, av::error_string(ret));
				return false;
			}
		}
		av_packet_unref(m_packet.get());
	}
}

bool ffmpeg_pcm_source::read(float* out, size_t frames, size_t& read) {
	read = 0;
	const size_t channels = size_t(m_format.channels);
	while (read < frames) {
		size_t available = (m_pending.size() - m_pending_start) / channels;
		if (available == 0) {
			m_pending.clear();
			m_pending_start = 0;
			if (!decode_more())
				return m_error.empty();
			continue;
		}
		size_t count = std::min(available, frames - read);
		std::memcpy(out + read * channels, m_pending.data() + m_pending_start, count * channels * sizeof(float));
		m_pending_start += count * channels;
		read += count;
	}
	return true;
}

}
