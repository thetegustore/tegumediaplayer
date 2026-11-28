#include "ffmpeg/loop_start_reader.hpp"

#include "ffmpeg/codec.hpp"

namespace tegu::ffmpeg_plugin {

loop_start_reader::loop_start_reader(std::string path, int stream_index, int64_t loop_start, const AVChannelLayout& layout, int rate, bool compress)
	: m_path(std::move(path)), m_stream_index(stream_index), m_loop_start(loop_start), m_rate(rate), m_compress(compress) {
	av_channel_layout_copy(&m_layout, &layout);
}

loop_start_reader::~loop_start_reader() {
	av_channel_layout_uninit(&m_layout);
}

bool loop_start_reader::open() {
	AVFormatContext* ic = nullptr;
	if (avformat_open_input(&ic, m_path.c_str(), nullptr, nullptr) < 0)
		return false;
	m_parts.format.reset(ic);
	if (avformat_find_stream_info(ic, nullptr) < 0 || m_stream_index >= int(ic->nb_streams))
		return false;
	for (unsigned i = 0; i < ic->nb_streams; i++)
		ic->streams[i]->discard = int(i) == m_stream_index ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
	m_parts.stream = ic->streams[m_stream_index];
	std::string error;
	av::codec_context_ptr ctx = open_codec(m_parts.stream, nullptr, 0, m_compress, error);
	if (!ctx)
		return false;
	m_parts.decoder = std::make_unique<packet_decoder>(std::move(ctx));
	return true;
}

bool loop_start_reader::step() {
	if (m_ready || m_failed)
		return false;
	if (!m_parts.decoder) {
		m_failed = !open();
		return !m_failed;
	}

	switch (m_parts.decoder->receive(m_frame.get())) {
	case packet_decoder::result::end:
		m_failed = true; // the loop starts past the end of the audio
		return false;
	case packet_decoder::result::needs_packet: {
		int ret = av_read_frame(m_parts.format.get(), m_packet.get());
		if (ret == AVERROR(EAGAIN))
			return true;
		if (ret < 0)
			m_parts.decoder->put_end();
		else if (m_packet->stream_index == m_stream_index)
			m_parts.decoder->put(m_packet.get());
		else
			av_packet_unref(m_packet.get());
		return true;
	}
	case packet_decoder::result::frame:
		break;
	}

	// The frames before the loop's start go, and the frame that holds it keeps what comes from it on
	int frames = m_parts.converter.convert(m_frame.get(), m_layout, m_rate, m_samples);
	av_frame_unref(m_frame.get());
	if (m_position + frames <= m_loop_start) {
		m_position += frames;
		return true;
	}
	size_t channels = size_t(m_layout.nb_channels);
	size_t keep_from = size_t(m_loop_start - m_position) * channels;
	m_parts.first.assign(m_samples.begin() + std::ptrdiff_t(keep_from), m_samples.begin() + std::ptrdiff_t(size_t(frames) * channels));
	m_position = m_loop_start;
	m_ready = true;
	return false;
}

}
