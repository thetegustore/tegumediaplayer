#include "ffmpeg/audio_converter.hpp"

#include <algorithm>
#include <utility>

namespace tegu::ffmpeg_plugin {

audio_converter::~audio_converter() {
	av_channel_layout_uninit(&m_layout);
}

audio_converter::audio_converter(audio_converter&& other) noexcept
	: m_swr(std::move(other.m_swr)), m_layout(other.m_layout), m_format(other.m_format), m_rate(other.m_rate) {
	other.m_layout = {};
}

audio_converter& audio_converter::operator=(audio_converter&& other) noexcept {
	if (this != &other) {
		av_channel_layout_uninit(&m_layout);
		m_swr = std::move(other.m_swr);
		m_layout = other.m_layout;
		other.m_layout = {};
		m_format = other.m_format;
		m_rate = other.m_rate;
	}
	return *this;
}

void audio_converter::reset() {
	m_swr.reset();
}

int audio_converter::convert(const AVFrame* frame, const AVChannelLayout& layout, int rate, std::vector<float>& samples) {
	AVChannelLayout in_layout = {};
	if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
		av_channel_layout_default(&in_layout, frame->ch_layout.nb_channels);
	else
		av_channel_layout_copy(&in_layout, &frame->ch_layout);
	if (!m_swr || m_format != frame->format || m_rate != frame->sample_rate || av_channel_layout_compare(&m_layout, &in_layout) != 0) {
		SwrContext* swr = nullptr;
		m_swr.reset();
		// swresample doesn't remix ambisonic layouts; when input and output match, pass unspecified
		// layouts of the same channel count so it converts only sample format and rate
		AVChannelLayout swr_out = layout;
		AVChannelLayout swr_in = in_layout;
		if (layout.order == AV_CHANNEL_ORDER_AMBISONIC && av_channel_layout_compare(&layout, &in_layout) == 0) {
			swr_out = {AV_CHANNEL_ORDER_UNSPEC, layout.nb_channels, {}, nullptr};
			swr_in = swr_out;
		}
		if (swr_alloc_set_opts2(&swr, &swr_out, AV_SAMPLE_FMT_FLT, rate, &swr_in, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr) < 0 || swr_init(swr) < 0) {
			swr_free(&swr);
			av_channel_layout_uninit(&in_layout);
			return 0;
		}
		m_swr.reset(swr);
		m_format = frame->format;
		m_rate = frame->sample_rate;
		av_channel_layout_uninit(&m_layout);
		av_channel_layout_copy(&m_layout, &in_layout);
	}
	av_channel_layout_uninit(&in_layout);

	int capacity = swr_get_out_samples(m_swr.get(), frame->nb_samples);
	if (capacity <= 0)
		return 0;
	samples.resize(size_t(capacity) * size_t(layout.nb_channels));
	auto* out = reinterpret_cast<uint8_t*>(samples.data());
	int frames = swr_convert(m_swr.get(), &out, capacity, const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
	return std::max(frames, 0);
}

}
