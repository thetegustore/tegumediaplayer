#include "ffmpeg/file_encoder.hpp"

#include "ffmpeg/formats/formats.hpp"
#include "util/text_compare.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <vector>

namespace tegu::ffmpeg_plugin {

namespace {

// Frames a variable-size encoder takes at a time
constexpr int chunk_frames = 4096;

// What an encoder lists for the config, or nothing for an encoder that takes anything
template <class T>
std::vector<T> supported(const AVCodec* codec, AVCodecConfig config) {
	const void* list = nullptr;
	int count = 0;
	if (avcodec_get_supported_config(nullptr, codec, config, 0, &list, &count) < 0 || !list)
		return {};
	return std::vector<T>(static_cast<const T*>(list), static_cast<const T*>(list) + count);
}

// Whether FFmpeg's demuxer made the tag about the source's encoding, which doesn't describe the
// audio. The muxer writes its own where the format has one.
bool is_technical_tag(std::string_view key) {
	constexpr std::string_view dropped[] = {"major_brand", "minor_version", "compatible_brands", "encoder", "handler_name", "vendor_id", "itunsmpb", "duration", "bps", "number_of_frames", "number_of_bytes"};
	std::string lower = ascii_lowercase(key);
	return lower.starts_with("_statistics") || std::find(std::begin(dropped), std::end(dropped), lower) != std::end(dropped);
}

// FFmpeg's layout of the speakers, whose numbers are FFmpeg's channels
AVChannelLayout layout_of(const tegu_speaker* speakers, int channels) {
	AVChannelLayout layout = {};
	if (!speakers) {
		av_channel_layout_default(&layout, channels);
		return layout;
	}
	if (av_channel_layout_custom_init(&layout, channels) < 0) {
		av_channel_layout_default(&layout, channels);
		return layout;
	}
	for (int i = 0; i < channels; i++)
		layout.u.map[i].id = speakers[i] == TEGU_SPEAKER_UNKNOWN ? AV_CHAN_UNKNOWN : AVChannel(speakers[i]);
	av_channel_layout_retype(&layout, AV_CHANNEL_ORDER_NATIVE, 0);
	return layout;
}

// The layout the encoder gets: the source's, or one the encoder takes of as many channels
AVChannelLayout pick_layout(const AVCodec* codec, const AVChannelLayout& source) {
	AVChannelLayout result = {};
	std::vector<AVChannelLayout> layouts = supported<AVChannelLayout>(codec, AV_CODEC_CONFIG_CHANNEL_LAYOUT);
	auto taken = std::find_if(layouts.begin(), layouts.end(), [&](const AVChannelLayout& l) { return av_channel_layout_compare(&l, &source) == 0; });
	if (layouts.empty() || taken != layouts.end()) {
		av_channel_layout_copy(&result, &source);
		return result;
	}
	auto same_count = std::find_if(layouts.begin(), layouts.end(), [&](const AVChannelLayout& l) { return l.nb_channels == source.nb_channels; });
	av_channel_layout_copy(&result, same_count != layouts.end() ? &*same_count : &layouts[0]);
	return result;
}

// The sample format of the depth, in whichever of its packed or planar forms the encoder takes. An
// encoder without a depth gets floating point where it takes it.
AVSampleFormat pick_sample_format(const AVCodec* codec, int bits) {
	AVSampleFormat packed = bits == 0 || bits == 32 ? AV_SAMPLE_FMT_FLT : bits > 16 ? AV_SAMPLE_FMT_S32 : AV_SAMPLE_FMT_S16;
	std::vector<AVSampleFormat> formats = supported<AVSampleFormat>(codec, AV_CODEC_CONFIG_SAMPLE_FORMAT);
	if (formats.empty())
		return packed;
	for (AVSampleFormat format : formats) {
		if (av_get_packed_sample_fmt(format) == packed)
			return format;
	}
	if (bits == 0) {
		for (AVSampleFormat format : formats) {
			if (av_get_packed_sample_fmt(format) == AV_SAMPLE_FMT_S16)
				return format;
		}
	}
	return formats[0];
}

// A frame that takes the encoder's samples, whose buffer FFmpeg makes when the frame has samples
bool prepare_frame(AVFrame* frame, AVSampleFormat format, int rate, const AVChannelLayout& layout, int samples) {
	av_frame_unref(frame);
	frame->format = format;
	frame->sample_rate = rate;
	frame->nb_samples = samples;
	if (av_channel_layout_copy(&frame->ch_layout, &layout) < 0)
		return false;
	return samples == 0 || av_frame_get_buffer(frame, 0) >= 0;
}

// The cover as a stream of its own, written as a single packet once the header is out
AVStream* add_cover_stream(AVFormatContext* oc, const tegu_export& request) {
	AVStream* stream = avformat_new_stream(oc, nullptr);
	if (!stream)
		return nullptr;
	bool png = request.cover_size > 4 && std::memcmp(request.cover, "\x89PNG", 4) == 0;
	stream->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
	stream->codecpar->codec_id = png ? AV_CODEC_ID_PNG : AV_CODEC_ID_MJPEG;
	stream->codecpar->width = request.cover_width;
	stream->codecpar->height = request.cover_height;
	stream->disposition |= AV_DISPOSITION_ATTACHED_PIC;
	return stream;
}

std::string with_reason(std::string_view what, int code) {
	return std::string(what) + ": " + av::error_string(code);
}

}

file_encoder::~file_encoder() {
	av_channel_layout_uninit(&m_in_layout);
	av_channel_layout_uninit(&m_out_layout);
}

std::unique_ptr<file_encoder> file_encoder::open(const tegu_export& request, std::string& error) {
	std::unique_ptr<file_encoder> encoder(new file_encoder);
	if (!encoder->start(request, error))
		return nullptr;
	return encoder;
}

bool file_encoder::start(const tegu_export& request, std::string& error) {
	const export_format* format = find_export_format(request.format ? request.format : "");
	if (!format || request.sample_rate <= 0 || request.channels <= 0 || request.quality < 0 || size_t(request.quality) >= format->info.qualities.size()) {
		error = "The player asked for an export the plugin doesn't write.";
		return false;
	}
	encoder_setup setup = format->setup(format->info.qualities[size_t(request.quality)]);

	// The encoder and the container
	const AVCodec* codec = avcodec_find_encoder_by_name(setup.encoder.c_str());
	if (!codec) {
		error = "FFmpeg has no " + setup.encoder + " encoder.";
		return false;
	}
	const AVOutputFormat* container = av_guess_format(format->muxer, nullptr, nullptr);
	if (!container) {
		error = std::string("FFmpeg has no ") + format->muxer + " container.";
		return false;
	}
	m_in_layout = layout_of(request.speakers, request.channels);
	m_out_layout = pick_layout(codec, m_in_layout);
	AVSampleFormat out_format = pick_sample_format(codec, setup.bits);
	int rate = request.sample_rate;

	AVFormatContext* opened = nullptr;
	if (int ret = avformat_alloc_output_context2(&opened, container, nullptr, nullptr); ret < 0) {
		error = with_reason("Can't create the file", ret);
		return false;
	}
	m_output.reset(opened);

	// Some muxers look at the extension of the name
	m_output->url = av_strdup(request.path);

	m_codec.reset(avcodec_alloc_context3(codec));
	AVCodecContext* ctx = m_codec.get();
	ctx->sample_rate = rate;
	ctx->sample_fmt = out_format;
	ctx->time_base = {1, rate};
	av_channel_layout_copy(&ctx->ch_layout, &m_out_layout);
	if (setup.bits == 24)
		ctx->bits_per_raw_sample = 24;
	if (setup.bit_rate > 0)
		ctx->bit_rate = setup.bit_rate;
	if (setup.quality >= 0) {
		ctx->flags |= AV_CODEC_FLAG_QSCALE;
		ctx->global_quality = FF_QP2LAMBDA * setup.quality;
	}
	if (m_output->oformat->flags & AVFMT_GLOBALHEADER)
		ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	AVDictionary* options = nullptr;
	for (const auto& [key, value] : setup.options)
		av_dict_set(&options, key.c_str(), value.c_str(), 0);
	int ret = avcodec_open2(ctx, codec, &options);
	av_dict_free(&options);
	if (ret < 0) {
		error = with_reason("Can't start the encoder", ret);
		return false;
	}

	m_stream = avformat_new_stream(m_output.get(), nullptr);
	if (!m_stream || avcodec_parameters_from_context(m_stream->codecpar, ctx) < 0) {
		error = with_reason("Can't create the file", AVERROR(ENOMEM));
		return false;
	}
	m_stream->time_base = ctx->time_base;

	// Tags and cover art, for the formats that hold them
	if (format->info.holds_tags) {
		std::string_view muxer = format->muxer;
		bool in_stream = muxer == "ogg" || muxer == "opus"; // these keep their tags in the audio stream
		for (int i = 0; i < request.tag_count; i++) {
			if (is_technical_tag(request.tags[i].key))
				continue;
			av_dict_set(&m_output->metadata, request.tags[i].key, request.tags[i].value, 0);
			if (in_stream)
				av_dict_set(&m_stream->metadata, request.tags[i].key, request.tags[i].value, 0);
		}
	}
	AVStream* cover_stream = format->info.holds_cover && request.cover && request.cover_size > 0 ? add_cover_stream(m_output.get(), request) : nullptr;

	if (!(m_output->oformat->flags & AVFMT_NOFILE)) {
		if (ret = avio_open(&m_output->pb, request.path, AVIO_FLAG_WRITE); ret < 0) {
			error = with_reason("Can't create the file", ret);
			return false;
		}
	}
	AVDictionary* muxer_options = nullptr;
	for (const auto& [key, value] : setup.muxer_options)
		av_dict_set(&muxer_options, key.c_str(), value.c_str(), 0);
	ret = avformat_write_header(m_output.get(), &muxer_options);
	av_dict_free(&muxer_options);
	if (ret < 0) {
		error = with_reason("Can't write the file", ret);
		return false;
	}
	if (cover_stream) {
		av::packet_ptr pkt(av_packet_alloc());
		if (av_new_packet(pkt.get(), int(request.cover_size)) >= 0) {
			std::memcpy(pkt->data, request.cover, request.cover_size);
			pkt->stream_index = cover_stream->index;
			pkt->pts = pkt->dts = 0;
			pkt->flags |= AV_PKT_FLAG_KEY;
			if (ret = av_interleaved_write_frame(m_output.get(), pkt.get()); ret < 0) {
				error = with_reason("Can't write the file", ret);
				return false;
			}
		}
	}

	// From the player's samples to the encoder's, at the same rate
	SwrContext* raw_swr = nullptr;
	if (ret = swr_alloc_set_opts2(&raw_swr, &m_out_layout, out_format, rate, &m_in_layout, AV_SAMPLE_FMT_FLT, rate, 0, nullptr); ret < 0) {
		error = with_reason("Can't convert the audio", ret);
		return false;
	}
	m_swr.reset(raw_swr);
	if (ret = swr_init(m_swr.get()); ret < 0) {
		error = with_reason("Can't convert the audio", ret);
		return false;
	}
	m_fifo.reset(av_audio_fifo_alloc(out_format, m_out_layout.nb_channels, 1));
	m_source_frame.reset(av_frame_alloc());
	m_converted.reset(av_frame_alloc());
	m_encoder_frame.reset(av_frame_alloc());
	m_packet.reset(av_packet_alloc());
	if (!m_fifo || !m_source_frame || !m_converted || !m_encoder_frame || !m_packet) {
		error = with_reason("Can't convert the audio", AVERROR(ENOMEM));
		return false;
	}
	m_source_frame->format = AV_SAMPLE_FMT_FLT;
	m_source_frame->sample_rate = rate;
	av_channel_layout_copy(&m_source_frame->ch_layout, &m_in_layout);
	m_frame_size = ctx->frame_size > 0 ? ctx->frame_size : chunk_frames;
	m_small_last = ctx->frame_size == 0 || (codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME);
	return true;
}

int file_encoder::write_frame(AVFrame* frame) {
	int result = avcodec_send_frame(m_codec.get(), frame);
	if (result < 0)
		return result;
	for (;;) {
		result = avcodec_receive_packet(m_codec.get(), m_packet.get());
		if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
			return 0;
		if (result < 0)
			return result;
		av_packet_rescale_ts(m_packet.get(), m_codec->time_base, m_stream->time_base);
		m_packet->stream_index = m_stream->index;
		result = av_interleaved_write_frame(m_output.get(), m_packet.get());
		if (result < 0)
			return result;
	}
}

bool file_encoder::encode_held(bool end, std::string& error) {
	AVSampleFormat format = m_codec->sample_fmt;
	while (av_audio_fifo_size(m_fifo.get()) >= m_frame_size || (end && av_audio_fifo_size(m_fifo.get()) > 0)) {
		int count = std::min(av_audio_fifo_size(m_fifo.get()), m_frame_size);
		if (!prepare_frame(m_encoder_frame.get(), format, m_codec->sample_rate, m_out_layout, m_frame_size) ||
			av_audio_fifo_read(m_fifo.get(), reinterpret_cast<void* const*>(m_encoder_frame->extended_data), count) < count) {
			error = with_reason("Can't convert the audio", AVERROR(ENOMEM));
			return false;
		}
		if (count < m_frame_size) {
			// An encoder of fixed frames takes a short last one only when it says so
			if (m_small_last)
				m_encoder_frame->nb_samples = count;
			else
				av_samples_set_silence(m_encoder_frame->extended_data, count, m_frame_size - count, m_out_layout.nb_channels, format);
		}
		m_encoder_frame->pts = m_next_pts;
		m_next_pts += m_encoder_frame->nb_samples;
		if (int ret = write_frame(m_encoder_frame.get()); ret < 0) {
			error = with_reason("The encoder failed", ret);
			return false;
		}
	}
	return true;
}

bool file_encoder::encode(const float* samples, uint32_t frames, std::string& error) {
	if (m_finished)
		return true;
	bool end = frames == 0;

	// What the converter gives back at the end is what it still holds
	av_frame_unref(m_converted.get());
	m_converted->format = m_codec->sample_fmt;
	m_converted->sample_rate = m_codec->sample_rate;
	av_channel_layout_copy(&m_converted->ch_layout, &m_out_layout);
	m_source_frame->data[0] = reinterpret_cast<uint8_t*>(const_cast<float*>(samples));
	m_source_frame->nb_samples = int(frames);
	if (int ret = swr_convert_frame(m_swr.get(), m_converted.get(), end ? nullptr : m_source_frame.get()); ret < 0) {
		error = with_reason("Can't convert the audio", ret);
		return false;
	}
	if (m_converted->nb_samples > 0 && av_audio_fifo_write(m_fifo.get(), reinterpret_cast<void* const*>(m_converted->extended_data), m_converted->nb_samples) < 0) {
		error = with_reason("Can't convert the audio", AVERROR(ENOMEM));
		return false;
	}
	if (!encode_held(end, error))
		return false;
	if (!end)
		return true;

	m_finished = true;
	if (int ret = write_frame(nullptr); ret < 0) {
		error = with_reason("The encoder failed", ret);
		return false;
	}
	if (int ret = av_write_trailer(m_output.get()); ret < 0) {
		error = with_reason("Can't write the file", ret);
		return false;
	}
	if (!(m_output->oformat->flags & AVFMT_NOFILE))
		avio_closep(&m_output->pb);
	return true;
}

}
