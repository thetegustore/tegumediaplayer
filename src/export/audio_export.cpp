#include "export/audio_export.hpp"

#include "export/error_text.hpp"
#include "ffmpeg/ffmpeg.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <system_error>
#include <vector>

namespace tegu {

namespace {

// Frames read from the source and written to a variable-size encoder at a time
constexpr size_t chunk_frames = 4096;

// What an encoder lists for the config, or nothing for an encoder that takes anything
template <class T>
std::vector<T> supported(const AVCodec* codec, AVCodecConfig config) {
	const void* list = nullptr;
	int count = 0;
	if (avcodec_get_supported_config(nullptr, codec, config, 0, &list, &count) < 0 || !list)
		return {};
	return std::vector<T>(static_cast<const T*>(list), static_cast<const T*>(list) + count);
}

AVChannelLayout layout_of(const pcm_source::format& format) {
	AVChannelLayout layout = {};
	if (!format.channel_mask || av_channel_layout_from_mask(&layout, format.channel_mask) < 0 || layout.nb_channels != format.channels) {
		av_channel_layout_uninit(&layout);
		av_channel_layout_default(&layout, format.channels);
	}
	return layout;
}

// The layout the encoder gets: the one asked for, or the source's. An encoder that doesn't take it
// gets a layout with as many channels, or else stereo.
AVChannelLayout pick_layout(const AVCodec* codec, const AVChannelLayout& source, int channels) {
	AVChannelLayout want = {};
	if (channels > 0)
		av_channel_layout_default(&want, channels);
	else
		av_channel_layout_copy(&want, &source);

	std::vector<AVChannelLayout> layouts = supported<AVChannelLayout>(codec, AV_CODEC_CONFIG_CHANNEL_LAYOUT);
	if (layouts.empty())
		return want;
	for (const AVChannelLayout& layout : layouts) {
		if (av_channel_layout_compare(&layout, &want) == 0)
			return want;
	}
	AVChannelLayout result = {};
	for (const AVChannelLayout& layout : layouts) {
		if (layout.nb_channels == want.nb_channels) {
			av_channel_layout_copy(&result, &layout);
			av_channel_layout_uninit(&want);
			return result;
		}
	}
	av_channel_layout_uninit(&want);
	av_channel_layout_default(&result, 2);
	for (const AVChannelLayout& layout : layouts) {
		if (av_channel_layout_compare(&layout, &result) == 0)
			return result;
	}
	av_channel_layout_copy(&result, &layouts[0]);
	return result;
}

// The rate asked for, or the source's, or the nearest one the encoder takes
int pick_sample_rate(const AVCodec* codec, int source, int rate) {
	int want = rate > 0 ? rate : source;
	std::vector<int> rates = supported<int>(codec, AV_CODEC_CONFIG_SAMPLE_RATE);
	if (rates.empty() || std::find(rates.begin(), rates.end(), want) != rates.end())
		return want;
	return *std::min_element(rates.begin(), rates.end(), [&](int a, int b) { return std::abs(a - want) < std::abs(b - want); });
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

// Adds the cover as a stream of its own, written as a single packet once the header is out
AVStream* add_cover_stream(AVFormatContext* oc, const export_cover& cover) {
	AVStream* stream = avformat_new_stream(oc, nullptr);
	if (!stream)
		return nullptr;
	stream->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
	stream->codecpar->codec_id = cover.kind == export_cover::type::png ? AV_CODEC_ID_PNG : AV_CODEC_ID_MJPEG;
	stream->codecpar->width = cover.width;
	stream->codecpar->height = cover.height;
	stream->disposition |= AV_DISPOSITION_ATTACHED_PIC;
	return stream;
}

// Deletes the file under construction unless the export is done. Declared before the output context,
// so the context closes the file first.
class partial_file {
public:
	explicit partial_file(std::filesystem::path path) : m_path(std::move(path)) {}
	~partial_file() {
		if (!m_done) {
			std::error_code ignored;
			std::filesystem::remove(m_path, ignored);
		}
	}

	partial_file(const partial_file&) = delete;
	partial_file& operator=(const partial_file&) = delete;

	const std::filesystem::path& path() const { return m_path; }
	void keep() { m_done = true; }

private:
	std::filesystem::path m_path;
	bool m_done = false;
};

}

export_result export_audio(pcm_source& source, const export_settings& settings, const std::filesystem::path& path, export_progress& progress) {
	auto fail = [](std::string error) { return export_result{export_status::failed, std::move(error)}; };
	auto fail_av = [&](string_id id, int code) { return fail(error_text(id, av::error_string(code))); };

	const export_format_info& info = settings.format->info();
	const quality_choice& quality = info.qualities[std::min(settings.quality, info.qualities.size() - 1)];
	encoder_setup setup = settings.format->setup(quality);

	const pcm_source::format in = source.pcm_format();
	if (in.sample_rate <= 0 || in.channels <= 0)
		return fail(to_utf8(ui_string(str::audio_export::bad_audio)));

	// The encoder and the container
	const AVCodec* codec = avcodec_find_encoder_by_name(setup.encoder.c_str());
	if (!codec)
		return fail(error_text(str::audio_export::no_encoder, setup.encoder));
	std::string muxer(info.muxer);
	const AVOutputFormat* container = av_guess_format(muxer.c_str(), nullptr, nullptr);
	if (!container)
		return fail(error_text(str::audio_export::no_container, muxer));

	AVChannelLayout in_layout = layout_of(in);
	AVChannelLayout out_layout = pick_layout(codec, in_layout, settings.channels);
	int out_rate = pick_sample_rate(codec, in.sample_rate, settings.sample_rate);
	AVSampleFormat out_format = pick_sample_format(codec, setup.bits);
	struct layouts_guard {
		AVChannelLayout* list[2];
		~layouts_guard() {
			for (AVChannelLayout* layout : list)
				av_channel_layout_uninit(layout);
		}
	} layouts{{&in_layout, &out_layout}};

	// Under another name until it is done, which keeps the extension the muxers look at
	std::filesystem::path partial_name = path;
	partial_name.replace_extension(L".part" + path.extension().wstring());
	partial_file partial(partial_name);
	AVFormatContext* opened = nullptr;
	if (int ret = avformat_alloc_output_context2(&opened, container, nullptr, nullptr); ret < 0)
		return fail_av(str::audio_export::cant_create, ret);
	av::output_context_ptr oc(opened);

	// Some muxers look at the extension of the name
	oc->url = av_strdup(to_utf8(partial.path().wstring()).c_str());

	av::codec_context_ptr ctx(avcodec_alloc_context3(codec));
	ctx->sample_rate = out_rate;
	ctx->sample_fmt = out_format;
	ctx->time_base = {1, out_rate};
	av_channel_layout_copy(&ctx->ch_layout, &out_layout);
	if (setup.bits == 24)
		ctx->bits_per_raw_sample = 24;
	if (setup.bit_rate > 0)
		ctx->bit_rate = setup.bit_rate;
	if (setup.quality >= 0) {
		ctx->flags |= AV_CODEC_FLAG_QSCALE;
		ctx->global_quality = FF_QP2LAMBDA * setup.quality;
	}
	if (oc->oformat->flags & AVFMT_GLOBALHEADER)
		ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	AVDictionary* options = nullptr;
	for (const auto& [key, value] : setup.options)
		av_dict_set(&options, key.c_str(), value.c_str(), 0);
	int ret = avcodec_open2(ctx.get(), codec, &options);
	av_dict_free(&options);
	if (ret < 0)
		return fail_av(str::audio_export::cant_start_encoder, ret);

	AVStream* stream = avformat_new_stream(oc.get(), nullptr);
	if (!stream)
		return fail_av(str::audio_export::cant_create, AVERROR(ENOMEM));
	if (ret = avcodec_parameters_from_context(stream->codecpar, ctx.get()); ret < 0)
		return fail_av(str::audio_export::cant_create, ret);
	stream->time_base = ctx->time_base;

	// Tags and cover art, for the formats that hold them
	const export_metadata& metadata = source.metadata();
	if (info.holds_tags) {
		bool in_stream = muxer == "ogg" || muxer == "opus"; // these keep their tags in the audio stream
		for (const auto& [key, value] : metadata.tags) {
			av_dict_set(&oc->metadata, key.c_str(), value.c_str(), 0);
			if (in_stream)
				av_dict_set(&stream->metadata, key.c_str(), value.c_str(), 0);
		}
	}
	AVStream* cover_stream = nullptr;
	if (info.holds_cover && metadata.cover && !metadata.cover->bytes.empty())
		cover_stream = add_cover_stream(oc.get(), *metadata.cover);

	if (!(oc->oformat->flags & AVFMT_NOFILE)) {
		if (ret = avio_open(&oc->pb, to_utf8(partial.path().wstring()).c_str(), AVIO_FLAG_WRITE); ret < 0)
			return fail_av(str::audio_export::cant_create, ret);
	}
	AVDictionary* muxer_options = nullptr;
	for (const auto& [key, value] : setup.muxer_options)
		av_dict_set(&muxer_options, key.c_str(), value.c_str(), 0);
	ret = avformat_write_header(oc.get(), &muxer_options);
	av_dict_free(&muxer_options);
	if (ret < 0)
		return fail_av(str::audio_export::cant_write, ret);
	if (cover_stream) {
		av::packet_ptr pkt(av_packet_alloc());
		const std::vector<uint8_t>& bytes = metadata.cover->bytes;
		if (av_new_packet(pkt.get(), int(bytes.size())) >= 0) {
			std::memcpy(pkt->data, bytes.data(), bytes.size());
			pkt->stream_index = cover_stream->index;
			pkt->pts = pkt->dts = 0;
			pkt->flags |= AV_PKT_FLAG_KEY;
			if (ret = av_interleaved_write_frame(oc.get(), pkt.get()); ret < 0)
				return fail_av(str::audio_export::cant_write, ret);
		}
	}

	// From the source's samples to the encoder's
	SwrContext* raw_swr = nullptr;
	if (ret = swr_alloc_set_opts2(&raw_swr, &out_layout, out_format, out_rate, &in_layout, AV_SAMPLE_FMT_FLT, in.sample_rate, 0, nullptr); ret < 0)
		return fail_av(str::audio_export::cant_convert, ret);
	av::swr_ptr swr(raw_swr);
	if (ret = swr_init(swr.get()); ret < 0)
		return fail_av(str::audio_export::cant_convert, ret);
	av::audio_fifo_ptr fifo(av_audio_fifo_alloc(out_format, out_layout.nb_channels, 1));
	av::frame_ptr source_frame(av_frame_alloc());
	av::frame_ptr converted(av_frame_alloc());
	av::frame_ptr encoder_frame(av_frame_alloc());
	av::packet_ptr packet(av_packet_alloc());
	if (!fifo || !source_frame || !converted || !encoder_frame || !packet)
		return fail_av(str::audio_export::cant_convert, AVERROR(ENOMEM));
	source_frame->format = AV_SAMPLE_FMT_FLT;
	source_frame->sample_rate = in.sample_rate;
	av_channel_layout_copy(&source_frame->ch_layout, &in_layout);

	// A frame, or the end for none, through the encoder into the file
	auto encode = [&](AVFrame* frame) {
		int result = avcodec_send_frame(ctx.get(), frame);
		if (result < 0)
			return result;
		for (;;) {
			result = avcodec_receive_packet(ctx.get(), packet.get());
			if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
				return 0;
			if (result < 0)
				return result;
			av_packet_rescale_ts(packet.get(), ctx->time_base, stream->time_base);
			packet->stream_index = stream->index;
			result = av_interleaved_write_frame(oc.get(), packet.get());
			if (result < 0)
				return result;
		}
	};

	const int frame_size = ctx->frame_size > 0 ? ctx->frame_size : int(chunk_frames);
	const bool small_last = ctx->frame_size == 0 || (codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME);
	const double total = source.duration() * in.sample_rate;
	std::vector<float> chunk(chunk_frames * size_t(in.channels));
	double frames_read = 0;
	int64_t next_pts = 0;

	for (bool end = false; !end;) {
		if (progress.cancel)
			return {export_status::canceled, {}};

		size_t got = 0;
		if (!source.read(chunk.data(), chunk_frames, got))
			return fail(source.error());
		end = got == 0;
		frames_read += double(got);
		progress.fraction = total > 0 ? std::min(1.0, frames_read / total) : double(NAN);

		// What the resampler gives back at the end is what it still holds
		av_frame_unref(converted.get());
		converted->format = out_format;
		converted->sample_rate = out_rate;
		av_channel_layout_copy(&converted->ch_layout, &out_layout);
		source_frame->data[0] = reinterpret_cast<uint8_t*>(chunk.data());
		source_frame->nb_samples = int(got);
		if (ret = swr_convert_frame(swr.get(), converted.get(), end ? nullptr : source_frame.get()); ret < 0)
			return fail_av(str::audio_export::cant_convert, ret);
		if (converted->nb_samples > 0 && av_audio_fifo_write(fifo.get(), reinterpret_cast<void* const*>(converted->extended_data), converted->nb_samples) < 0)
			return fail_av(str::audio_export::cant_convert, AVERROR(ENOMEM));

		// Whole frames while there are some, and at the end the rest
		while (av_audio_fifo_size(fifo.get()) >= frame_size || (end && av_audio_fifo_size(fifo.get()) > 0)) {
			int count = std::min(av_audio_fifo_size(fifo.get()), frame_size);
			if (!prepare_frame(encoder_frame.get(), out_format, out_rate, out_layout, frame_size))
				return fail_av(str::audio_export::cant_convert, AVERROR(ENOMEM));
			if (av_audio_fifo_read(fifo.get(), reinterpret_cast<void* const*>(encoder_frame->extended_data), count) < count)
				return fail_av(str::audio_export::cant_convert, AVERROR(ENOMEM));
			if (count < frame_size) {
				// An encoder of fixed frames takes a short last one only when it says so
				if (small_last)
					encoder_frame->nb_samples = count;
				else
					av_samples_set_silence(encoder_frame->extended_data, count, frame_size - count, out_layout.nb_channels, out_format);
			}
			encoder_frame->pts = next_pts;
			next_pts += encoder_frame->nb_samples;
			if (ret = encode(encoder_frame.get()); ret < 0)
				return fail_av(str::audio_export::encoder_failed, ret);
		}
	}

	if (ret = encode(nullptr); ret < 0)
		return fail_av(str::audio_export::encoder_failed, ret);
	if (ret = av_write_trailer(oc.get()); ret < 0)
		return fail_av(str::audio_export::cant_write, ret);

	// The context closes the file before it replaces the target
	if (!(oc->oformat->flags & AVFMT_NOFILE))
		avio_closep(&oc->pb);
	std::error_code error;
	std::filesystem::rename(partial.path(), path, error);
	if (error)
		return fail(error_text(str::audio_export::cant_replace, error.message()));
	partial.keep();
	progress.fraction = 1;
	return {};
}

}
