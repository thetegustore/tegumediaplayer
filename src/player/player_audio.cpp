// Audio output, which resamples decoded audio frames and mixes them into the device's speakers on the
// output's thread

#include "player/player.hpp"

#include "player/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tegu {

namespace {

// Seconds of output that the resampler makes from decoded audio at a time. At a low speed, a whole
// decoded frame would last for seconds, and a change of speed would wait for it to play out.
constexpr double longest_resampled = 0.02;

// The device's speakers, from its channel mask, or the usual layout for its channel count when the
// mask doesn't name as many
speaker_layout device_speakers(const audio_output::format& fmt) {
	speaker_layout speakers = speakers_of_mask(fmt.channel_mask);
	return speakers.size() == size_t(fmt.channels) ? speakers : usual_layout(fmt.channels);
}

// Mixes what the resampler gave into the buffer for the device and the visualizers' stereo
void mix_resampled(audio_output_state& a, int in_channels) {
	size_t frames = a.resampled.size() / size_t(in_channels);
	a.buffer.resize(frames * size_t(a.out.channels));
	a.tap_buffer.resize(frames * 2);
	a.mix->apply(a.resampled.data(), frames, a.buffer.data());
	if (a.crossover)
		a.crossover->process(a.buffer.data(), frames);
	a.tap_mix->apply(a.resampled.data(), frames, a.tap_buffer.data());
	a.count = uint32_t(frames);
	a.pos = 0;
}

// Puts the samples the resampler still holds into the buffer, which then plays from where the
// resampler stood. Returns whether it held any.
bool flush_resampler(audio_output_state& a) {
	int channels = a.resample->channels();
	double pts = a.next_pts - a.resample->latency() / a.in_rate;
	a.resampled.clear();
	a.resample->flush(a.resampled);
	if (a.resampled.empty())
		return false;
	mix_resampled(a, channels);
	a.pts = pts;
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
			m_tap->write(a.tap_buffer.data() + a.pos * 2, n, 2, uint32_t(fmt.sample_rate), plays_at + written / rate);
		a.pos += n;
		written += n;
		s.audio_taken_until = a.pts + a.pos * a.speed / rate;
	}

	// Not decoded in time, or nothing left to play. Waiting for the first audio after opening or a
	// seek doesn't count as a gap.
	if (written < frames) {
		if (m_tap)
			m_tap->write(nullptr, frames - written, 2, uint32_t(fmt.sample_rate), plays_at + written / rate);
		std::memset(out + written * channels, 0, (frames - written) * channels * sizeof(float));
		int serial = s.audio_serial;
		if (a.serial == serial && s.audio_finished != serial)
			s.stats.audio_gaps++;
	}
	a.limiter.process(out, frames, channels, fmt.sample_rate, m_limiter);

	// The device plays what is ahead of out at the speed it was resampled for
	if (!std::isnan(first_pts))
		s.audio_clock.set_at(first_pts - delay * a.speed, first_serial, clock_time(), first_pts);
}

bool player::drain_resampler(session& s, const audio_output::format& fmt) {
	audio_output_state& a = s.audio_out;
	int serial = s.audio_serial;
	if (s.audio_finished != serial)
		return false;
	if (a.serial == serial && a.resample && a.out == fmt && !a.resampler_drained) {
		a.resampler_drained = true;
		if (flush_resampler(a))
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
	audio_conversion conversion = *m_audio_conversion.load();

	// A device of other speakers, or other speaker settings, takes new mixes and crossover. The
	// samples resampled for the old device's rate start over.
	if (a.out != fmt || a.conversion != conversion) {
		if (a.out.sample_rate != fmt.sample_rate || a.conversion.resampler != conversion.resampler || a.conversion.zero_crossings != conversion.zero_crossings)
			a.resample.reset();
		a.mix.reset();
		a.tap_mix.reset();
		a.crossover.reset();
		a.out = fmt;
		a.conversion = conversion;
	}

	for (;;) {
		auto* q = s.audio_frames.peek();
		if (!q)
			return drain_resampler(s, fmt);
		if (q->serial != s.audio_serial || s.past_end(q->pts)) {
			s.audio_frames.pop();
			continue;
		}

		// The first frame after a seek starts the resampler and stateful speaker filters over and
		// looks up what to skip
		if (q->serial != a.serial) {
			a.serial = q->serial;
			a.drop_until = s.drop_before;
			a.next_pts = NAN;
			a.resample.reset();
			if (a.mix)
				a.mix->reset();
			if (a.crossover)
				a.crossover->reset();
			a.resampler_drained = false;
		}

		// A resampler for another input format first plays out what it holds, or those samples would
		// be skipped. A change of speed takes effect from the next output frame.
		audio_frame& frame = q->frame;
		if (a.resample && (a.in_rate != frame.sample_rate || a.resample->channels() != frame.channels)) {
			bool held = flush_resampler(a);
			a.resample.reset();
			if (held)
				return true;
		}

		int remaining = frame.frames() - q->consumed;
		if (remaining <= 0 || frame.sample_rate <= 0 || s.audio_speakers.size() != size_t(frame.channels)) {
			s.audio_frames.pop();
			continue;
		}
		if (!a.resample) {
			a.resample = std::make_unique<resampler>(conversion.resampler, frame.channels, conversion.zero_crossings);
			a.in_rate = frame.sample_rate;
		}
		if (!a.mix || a.in_speakers != s.audio_speakers) {
			speaker_layout stereo = usual_layout(2);
			speaker_layout target = resolve_output_speakers(device_speakers(fmt), conversion.speaker_layout);
			a.in_speakers = s.audio_speakers;
			a.mix = std::make_unique<channel_mix>(s.audio_speakers, target, conversion.mix(), fmt.sample_rate);
			mix_options tap_options;
			tap_options.levels = conversion.levels;
			tap_options.prevent_clipping = conversion.prevent_clipping;
			a.tap_mix = std::make_unique<channel_mix>(s.audio_speakers, stereo, tap_options);
			if (conversion.subwoofer_crossover > 0)
				a.crossover = std::make_unique<subwoofer_crossover>(target, fmt.sample_rate, conversion.subwoofer_crossover);
			else
				a.crossover.reset();
		}
		a.speed = m_speed;
		a.resample->set_ratio(double(frame.sample_rate) * a.speed / fmt.sample_rate);
		double pts = std::isnan(q->pts) ? a.next_pts : q->pts + double(q->consumed) / frame.sample_rate;

		// After an exact seek, start at the target time
		if (!std::isnan(a.drop_until) && !std::isnan(pts)) {
			double skip = std::ceil((a.drop_until - pts) * frame.sample_rate);
			if (skip >= remaining) {
				a.next_pts = pts + double(remaining) / frame.sample_rate;
				s.audio_frames.pop();
				continue;
			}
			if (skip > 0) {
				q->consumed += int(skip);
				remaining -= int(skip);
				pts += skip / frame.sample_rate;
			}
			a.drop_until = NAN;
		}

		// The next slice of the frame. Its output plays from where the resampler stood, which is the
		// input it holds back before the slice.
		int slice = std::min(remaining, std::max(1, int(std::ceil(longest_resampled * frame.sample_rate * a.speed))));
		double output_pts = pts - a.resample->latency() / frame.sample_rate;
		a.resampled.clear();
		a.resample->process(frame.samples.data() + size_t(q->consumed) * size_t(frame.channels), size_t(slice), a.resampled);
		q->consumed += slice;
		a.next_pts = pts + double(slice) / frame.sample_rate;
		if (q->consumed >= frame.frames())
			s.audio_frames.pop();
		if (a.resampled.empty())
			continue;

		mix_resampled(a, frame.channels);
		a.pts = output_pts;
		return true;
	}
}

}
