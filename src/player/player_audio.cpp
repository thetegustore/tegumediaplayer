// Audio output, which resamples decoded audio frames to the device format on the output's thread

#include "player/player.hpp"

#include "player/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tegu {

namespace {

// The largest rate that swresample starts with for any ratio. At 2^20, it fails to start for ratios
// without a small common factor.
constexpr double largest_resampler_rate = 1 << 19;

// Seconds of output that the resampler makes from decoded audio at a time. At a low speed, a whole
// decoded frame would last for seconds, and a change of speed would wait for it to play out.
constexpr double longest_resampled = 0.02;

// The rates the resampler converts between, so the input plays at the speed. At other speeds than
// 1, the ratio is kept as precisely as the resampler's rates allow.
void resampler_rates(int in_rate, int out_rate, double speed, int& resampler_in, int& resampler_out) {
	if (speed == 1) {
		resampler_in = in_rate;
		resampler_out = out_rate;
		return;
	}
	double ratio = in_rate * speed / out_rate;
	if (ratio >= 1) {
		resampler_in = int(largest_resampler_rate);
		resampler_out = int(std::max(1.0, std::round(largest_resampler_rate / ratio)));
	} else {
		resampler_in = int(std::max(1.0, std::round(largest_resampler_rate * ratio)));
		resampler_out = int(largest_resampler_rate);
	}
}

// Whether the resampler was set up for the frame's format, the output format and the speed
bool resampler_matches(const audio_output_state& a, const AVFrame* frame, const audio_output::format& fmt, double speed) {
	return a.swr && a.in_format == frame->format && a.in_rate == frame->sample_rate && av_channel_layout_compare(&a.in_layout, &frame->ch_layout) == 0 && a.out == fmt && a.speed == speed;
}

// Puts the samples the resampler still holds into the buffer, which then plays from the next input
// time, as each resampled slice plays from the time of its input. Returns whether it held any.
bool flush_resampler(audio_output_state& a, const audio_output::format& fmt) {
	int capacity = swr_get_out_samples(a.swr.get(), 0);
	a.buffer.resize(size_t(std::max(capacity, 0)) * size_t(fmt.channels));
	auto* dst = reinterpret_cast<uint8_t*>(a.buffer.data());
	int n = capacity > 0 ? swr_convert(a.swr.get(), &dst, capacity, nullptr, 0) : 0;
	if (n <= 0)
		return false;
	a.count = uint32_t(n);
	a.pts = a.next_pts;
	return true;
}

bool configure_resampler(audio_output_state& a, const AVFrame* frame, const audio_output::format& fmt, double speed) {
	if (resampler_matches(a, frame, fmt, speed))
		return true;

	a.swr.reset();
	AVChannelLayout out_layout = {};
	if (!fmt.channel_mask || av_channel_layout_from_mask(&out_layout, fmt.channel_mask) < 0 || out_layout.nb_channels != fmt.channels) {
		av_channel_layout_uninit(&out_layout);
		av_channel_layout_default(&out_layout, fmt.channels);
	}

	int resampler_in = 0, resampler_out = 0;
	resampler_rates(frame->sample_rate, fmt.sample_rate, speed, resampler_in, resampler_out);
	SwrContext* swr = nullptr;
	int ret = swr_alloc_set_opts2(&swr, &out_layout, AV_SAMPLE_FMT_FLT, resampler_out, &frame->ch_layout, AVSampleFormat(frame->format), resampler_in, 0, nullptr);
	av_channel_layout_uninit(&out_layout);
	if (ret < 0 || swr_init(swr) < 0) {
		swr_free(&swr);
		return false;
	}

	a.swr.reset(swr);
	a.in_format = frame->format;
	a.in_rate = frame->sample_rate;
	av_channel_layout_uninit(&a.in_layout);
	av_channel_layout_copy(&a.in_layout, &frame->ch_layout);
	a.out = fmt;
	a.speed = speed;
	return true;
}

}

void player::fill_audio(session& s, float* out, uint32_t frames, const audio_output::format& fmt, double delay) {
	audio_output_state& a = s.audio_out;
	size_t channels = size_t(fmt.channels);
	double rate = fmt.sample_rate;
	float volume = m_muted ? 0.0f : m_volume.load();
	float gain = volume * volume * volume;

	uint32_t written = 0;
	double first_pts = NAN; // of out[0], had the device played the buffer without gaps
	int first_serial = -1;
	double plays_at = clock_time() + delay; // when out[0] plays
	while (written < frames) {
		if (a.pos >= a.count || a.serial != s.audio_serial || a.out != fmt) {
			if (!refill_audio(s, fmt))
				break;
			continue;
		}

		uint32_t n = std::min(frames - written, a.count - a.pos);
		if (std::isnan(first_pts) && !std::isnan(a.pts)) {
			first_pts = a.pts + (a.pos - double(written)) * a.speed / rate;
			first_serial = a.serial;
		}
		const float* src = a.buffer.data() + a.pos * channels;
		float* dst = out + written * channels;
		for (size_t i = 0; i < n * channels; i++)
			dst[i] = src[i] * gain;

		// Visualizers see the audio at the file's own level, whatever the volume
		if (m_tap)
			m_tap->write(src, n, uint32_t(channels), uint32_t(fmt.sample_rate), plays_at + written / rate);
		a.pos += n;
		written += n;
		s.audio_taken_until = a.pts + a.pos * a.speed / rate;
	}

	// Not decoded in time, or nothing left to play. Waiting for the first audio after opening or a
	// seek doesn't count as a gap.
	if (written < frames) {
		if (m_tap)
			m_tap->write(nullptr, frames - written, uint32_t(channels), uint32_t(fmt.sample_rate), plays_at + written / rate);
		std::memset(out + written * channels, 0, (frames - written) * channels * sizeof(float));
		int serial = s.audio_serial;
		if (a.serial == serial && s.audio_finished != serial)
			s.stats.audio_gaps++;
	}
	a.limiter.process(out, frames, channels, fmt.sample_rate, m_limiter);

	// The device plays what is ahead of out at the speed it was resampled for
	if (!std::isnan(first_pts))
		s.audio_clock.set_at(first_pts - delay * a.speed, first_serial, clock_time());
}

bool player::drain_resampler(session& s, const audio_output::format& fmt) {
	audio_output_state& a = s.audio_out;
	int serial = s.audio_serial;
	if (s.audio_finished != serial)
		return false;
	if (a.serial == serial && a.swr && !a.resampler_drained) {
		a.resampler_drained = true;
		if (flush_resampler(a, fmt))
			return true;
	}

	// A stream that ended without a sample, such as after a seek to its end, has nothing to play out
	if (a.serial != serial)
		s.audio_taken_until = NAN;
	s.audio_drained = serial;
	return false;
}

bool player::refill_audio(session& s, const audio_output::format& fmt) {
	audio_output_state& a = s.audio_out;
	a.pos = a.count = 0;

	for (;;) {
		queued_frame* q = s.audio_frames.peek();
		if (!q)
			return drain_resampler(s, fmt);
		if (q->serial != s.audio_serial || s.past_end(q->pts)) {
			s.audio_frames.pop();
			continue;
		}

		// The first frame after a seek starts the resampler over and looks up what to skip
		if (q->serial != a.serial) {
			a.serial = q->serial;
			a.drop_until = s.drop_before;
			a.next_pts = NAN;
			a.swr.reset();
			a.resampler_drained = false;
		}

		// A resampler for another speed or input format first plays out what the old one holds, or
		// those samples would be skipped
		AVFrame* frame = q->frame;
		double speed = m_speed;
		if (a.swr && a.out == fmt && !resampler_matches(a, frame, fmt, speed)) {
			bool held = flush_resampler(a, fmt);
			a.swr.reset();
			if (held)
				return true;
		}

		int remaining = frame->nb_samples - q->consumed;
		if (remaining <= 0 || frame->sample_rate <= 0 || !configure_resampler(a, frame, fmt, speed)) {
			s.audio_frames.pop();
			continue;
		}
		double pts = std::isnan(q->pts) ? a.next_pts : q->pts + double(q->consumed) / frame->sample_rate;

		// After an exact seek, start at the target time
		if (!std::isnan(a.drop_until) && !std::isnan(pts)) {
			double skip = std::ceil((a.drop_until - pts) * frame->sample_rate);
			if (skip >= remaining) {
				a.next_pts = pts + double(remaining) / frame->sample_rate;
				s.audio_frames.pop();
				continue;
			}
			if (skip > 0) {
				q->consumed += int(skip);
				remaining -= int(skip);
				pts += skip / frame->sample_rate;
			}
			a.drop_until = NAN;
		}

		// The next slice of the frame
		int slice = std::min(remaining, std::max(1, int(std::ceil(longest_resampled * frame->sample_rate * a.speed))));
		AVSampleFormat format = AVSampleFormat(frame->format);
		bool planar = av_sample_fmt_is_planar(format);
		size_t offset = size_t(q->consumed) * size_t(av_get_bytes_per_sample(format)) * size_t(planar ? 1 : frame->ch_layout.nb_channels);
		a.planes.resize(planar ? size_t(frame->ch_layout.nb_channels) : 1);
		for (size_t i = 0; i < a.planes.size(); i++)
			a.planes[i] = frame->extended_data[i] + offset;

		int capacity = swr_get_out_samples(a.swr.get(), slice);
		a.buffer.resize(size_t(std::max(capacity, 0)) * size_t(fmt.channels));
		auto* dst = reinterpret_cast<uint8_t*>(a.buffer.data());
		int n = swr_convert(a.swr.get(), &dst, capacity, a.planes.data(), slice);
		q->consumed += slice;
		a.next_pts = pts + double(slice) / frame->sample_rate;
		if (q->consumed >= frame->nb_samples)
			s.audio_frames.pop();
		if (n <= 0)
			continue;

		a.count = uint32_t(n);
		a.pts = pts;
		return true;
	}
}

}
