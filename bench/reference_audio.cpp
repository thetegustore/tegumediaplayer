#include "reference_audio.hpp"

#include "ffmpeg/ffmpeg.hpp"
#include "util/utf8.hpp"

#include <algorithm>

namespace tegu {

reference_audio decode_reference_audio(const std::wstring& path, double head_seconds, double tail_seconds) {
	reference_audio out;

	AVFormatContext* raw = nullptr;
	if (avformat_open_input(&raw, to_utf8(path).c_str(), nullptr, nullptr) < 0)
		return out;
	av::format_context_ptr ic(raw);
	if (avformat_find_stream_info(ic.get(), nullptr) < 0)
		return out;

	// The same stream choice the player makes
	int video = av_find_best_stream(ic.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
	int index = av_find_best_stream(ic.get(), AVMEDIA_TYPE_AUDIO, -1, video, nullptr, 0);
	if (index < 0)
		return out;
	AVStream* st = ic->streams[index];
	const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
	if (!codec)
		return out;
	av::codec_context_ptr ctx(avcodec_alloc_context3(codec));
	if (avcodec_parameters_to_context(ctx.get(), st->codecpar) < 0)
		return out;
	ctx->pkt_timebase = st->time_base;
	if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
		return out;

	const AVChannelLayout& layout = st->codecpar->ch_layout;
	out.format.sample_rate = st->codecpar->sample_rate;
	out.format.channels = layout.nb_channels;
	out.format.channel_mask = layout.order == AV_CHANNEL_ORDER_NATIVE ? uint32_t(layout.u.mask) : 0;

	size_t channels = size_t(out.format.channels);
	size_t head_values = size_t(head_seconds * out.format.sample_rate) * channels;
	size_t tail_values = size_t(tail_seconds * out.format.sample_rate) * channels;
	auto keep = [&](const float* values, size_t count) {
		size_t to_head = std::min(count, head_values - std::min(head_values, out.head.size()));
		out.head.insert(out.head.end(), values, values + to_head);
		out.tail.insert(out.tail.end(), values, values + count);
		out.frames += int64_t(count / channels);
		// Drop the oldest tail samples in large steps, not on every frame
		if (out.tail.size() > 2 * tail_values) {
			size_t drop = out.tail.size() - tail_values;
			out.tail.erase(out.tail.begin(), out.tail.begin() + ptrdiff_t(drop));
		}
	};

	av::swr_ptr swr;
	av::packet_ptr pkt(av_packet_alloc());
	av::frame_ptr frame(av_frame_alloc());
	std::vector<float> converted;
	auto receive = [&] {
		while (avcodec_receive_frame(ctx.get(), frame.get()) >= 0) {
			if (!swr) {
				SwrContext* s = nullptr;
				if (swr_alloc_set_opts2(&s, &frame->ch_layout, AV_SAMPLE_FMT_FLT, frame->sample_rate, &frame->ch_layout, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr) < 0 || swr_init(s) < 0) {
					swr_free(&s);
					return;
				}
				swr.reset(s);
			}
			int capacity = swr_get_out_samples(swr.get(), frame->nb_samples);
			converted.resize(size_t(capacity) * size_t(out.format.channels));
			auto* dst = reinterpret_cast<uint8_t*>(converted.data());
			int n = swr_convert(swr.get(), &dst, capacity, frame->extended_data, frame->nb_samples);
			if (n > 0)
				keep(converted.data(), size_t(n) * channels);
			av_frame_unref(frame.get());
		}
	};
	while (av_read_frame(ic.get(), pkt.get()) >= 0) {
		if (pkt->stream_index == index && avcodec_send_packet(ctx.get(), pkt.get()) >= 0)
			receive();
		av_packet_unref(pkt.get());
	}
	avcodec_send_packet(ctx.get(), nullptr);
	receive();

	if (out.tail.size() > tail_values)
		out.tail.erase(out.tail.begin(), out.tail.end() - ptrdiff_t(tail_values));
	out.tail_start = out.frames - int64_t(out.tail.size() / channels);
	return out;
}

}
