#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "audio/speaker_layout.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

namespace tegu::test {

// A file's audio decoded straight with FFmpeg, for the tests that compare the FFmpeg plugin with
// FFmpeg itself: the stream FFmpeg calls best, as 32-bit float samples at the stream's rate,
// interleaved in the stream's channel order
struct ffmpeg_audio {
	int sample_rate = 0;
	speaker_layout speakers;
	std::vector<float> samples;
};

// The decoder opens with the options, such as {{"drc_scale", "0"}}
inline std::optional<ffmpeg_audio> decode_with_ffmpeg(const std::filesystem::path& path, std::initializer_list<std::pair<const char*, const char*>> decoder_options = {}) {
	AVFormatContext* opened = nullptr;
	if (avformat_open_input(&opened, to_utf8(path.wstring()).c_str(), nullptr, nullptr) < 0)
		return std::nullopt;
	av::format_context_ptr file(opened);
	if (avformat_find_stream_info(file.get(), nullptr) < 0)
		return std::nullopt;
	int index = av_find_best_stream(file.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
	if (index < 0)
		return std::nullopt;
	AVStream* stream = file->streams[index];
	const AVCodec* decoder = avcodec_find_decoder(stream->codecpar->codec_id);
	if (!decoder)
		return std::nullopt;
	av::codec_context_ptr codec(avcodec_alloc_context3(decoder));
	if (avcodec_parameters_to_context(codec.get(), stream->codecpar) < 0)
		return std::nullopt;
	codec->pkt_timebase = stream->time_base;
	AVDictionary* options = nullptr;
	for (const auto& [key, value] : decoder_options)
		av_dict_set(&options, key, value, 0);
	int opened_codec = avcodec_open2(codec.get(), decoder, &options);
	av_dict_free(&options);
	if (opened_codec < 0)
		return std::nullopt;

	ffmpeg_audio result;
	AVChannelLayout layout = {};
	av::swr_ptr swr;
	auto convert = [&](const AVFrame* frame) {
		// The first frame sets the format, and a layout of unknown order is the usual one
		if (!swr) {
			if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC || av_channel_layout_copy(&layout, &frame->ch_layout) < 0)
				av_channel_layout_default(&layout, frame->ch_layout.nb_channels);
			result.sample_rate = frame->sample_rate;
			for (int c = 0; c < layout.nb_channels; c++)
				result.speakers.push_back(tegu_speaker(av_channel_layout_channel_from_index(&layout, unsigned(c))));
			SwrContext* raw = nullptr;
			if (swr_alloc_set_opts2(&raw, &layout, AV_SAMPLE_FMT_FLT, frame->sample_rate, &layout, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr) < 0)
				return false;
			swr.reset(raw);
			if (swr_init(swr.get()) < 0)
				return false;
		}
		int in = frame ? frame->nb_samples : 0;
		int capacity = swr_get_out_samples(swr.get(), in);
		if (capacity < 0)
			return false;
		size_t old_size = result.samples.size();
		result.samples.resize(old_size + size_t(capacity) * size_t(layout.nb_channels));
		uint8_t* out[1] = {reinterpret_cast<uint8_t*>(result.samples.data() + old_size)};
		int converted = swr_convert(swr.get(), out, capacity, frame ? frame->extended_data : nullptr, in);
		if (converted < 0)
			return false;
		result.samples.resize(old_size + size_t(converted) * size_t(layout.nb_channels));
		return true;
	};

	av::frame_ptr frame(av_frame_alloc());
	av::packet_ptr packet(av_packet_alloc());
	bool ok = true;
	bool flushed = false;
	while (ok) {
		int ret = avcodec_receive_frame(codec.get(), frame.get());
		if (ret >= 0) {
			ok = convert(frame.get());
			av_frame_unref(frame.get());
			continue;
		}
		if (ret == AVERROR_EOF)
			break;
		if (ret != AVERROR(EAGAIN)) {
			ok = false;
			break;
		}
		if (av_read_frame(file.get(), packet.get()) < 0) {
			if (flushed) {
				ok = false;
				break;
			}
			flushed = true;
			avcodec_send_packet(codec.get(), nullptr);
			continue;
		}
		if (packet->stream_index == index)
			avcodec_send_packet(codec.get(), packet.get());
		av_packet_unref(packet.get());
	}
	if (ok && swr)
		ok = convert(nullptr);
	av_channel_layout_uninit(&layout);
	if (!ok || !swr)
		return std::nullopt;
	return result;
}

// Interleaved float samples of the channels at another rate, through swresample at its default
// settings, with what it holds at the end
inline std::vector<float> resample_with_ffmpeg(const std::vector<float>& samples, int channels, int from_rate, int to_rate) {
	AVChannelLayout layout = {};
	av_channel_layout_default(&layout, channels);
	SwrContext* raw = nullptr;
	std::vector<float> result;
	if (swr_alloc_set_opts2(&raw, &layout, AV_SAMPLE_FMT_FLT, to_rate, &layout, AV_SAMPLE_FMT_FLT, from_rate, 0, nullptr) < 0)
		return result;
	av::swr_ptr swr(raw);
	av_channel_layout_uninit(&layout);
	if (swr_init(swr.get()) < 0)
		return result;
	int in_frames = int(samples.size() / size_t(channels));
	for (const float* in : {samples.data(), static_cast<const float*>(nullptr)}) {
		int frames = in ? in_frames : 0;
		int capacity = swr_get_out_samples(swr.get(), frames);
		size_t old_size = result.size();
		result.resize(old_size + size_t(capacity) * size_t(channels));
		uint8_t* out[1] = {reinterpret_cast<uint8_t*>(result.data() + old_size)};
		const uint8_t* from[1] = {reinterpret_cast<const uint8_t*>(in)};
		int converted = swr_convert(swr.get(), out, capacity, in ? from : nullptr, frames);
		result.resize(old_size + size_t(std::max(converted, 0)) * size_t(channels));
	}
	return result;
}

}
