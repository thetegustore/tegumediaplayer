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

// Buffered frames inside the HRTF / ambisonic convolver, in output sample rate frames
size_t convolver_latency(const audio_output_state& a) {
	if (a.ambisonics)
		return a.ambisonics->latency();
	if (a.virtualizer)
		return a.virtualizer->latency();
	return 0;
}

// Seconds of the media the time stretch holds back, which it takes at the device's rate before the
// speed applies
double stretch_latency(const audio_output_state& a) {
	return a.stretch ? a.stretch->latency() / a.out.sample_rate : 0;
}

// Mixes stereo binaural samples into the device's buffer and the visualizers' stereo buffer
void mix_binaural(audio_output_state& a) {
	size_t frames = a.binaural.size() / 2;
	a.buffer.resize(frames * size_t(a.out.channels));
	a.mix->apply(a.binaural.data(), frames, a.buffer.data());
	a.tap_buffer = a.binaural;
	a.count = uint32_t(frames);
	a.pos = 0;
}

// Mixes what the resampler gave into the buffer for the device and the visualizers' stereo
void mix_resampled(audio_output_state& a, int in_channels) {
	size_t frames = a.resampled.size() / size_t(in_channels);
	if (a.ambisonics || a.virtualizer) {
		a.binaural.clear();
		if (a.ambisonics)
			a.ambisonics->process(a.resampled.data(), frames, a.binaural);
		else
			a.virtualizer->process(a.resampled.data(), frames, a.binaural);
		mix_binaural(a);
		return;
	}
	a.buffer.resize(frames * size_t(a.out.channels));
	a.tap_buffer.resize(frames * 2);
	a.mix->apply(a.resampled.data(), frames, a.buffer.data());
	if (a.crossover)
		a.crossover->process(a.buffer.data(), frames);
	if (a.crossfeed_filter && a.out.channels == 2)
		a.crossfeed_filter->process(a.buffer.data(), frames);
	a.tap_mix->apply(a.resampled.data(), frames, a.tap_buffer.data());
	a.count = uint32_t(frames);
	a.pos = 0;
}

// Puts the samples the resampler (and any convolver) still holds into the buffer, which then plays
// from where they stood. Returns whether any samples came out.
bool flush_resampler(audio_output_state& a) {
	int channels = a.resample->channels();
	double pts = a.next_pts - a.resample->latency() / a.in_rate - stretch_latency(a) - double(convolver_latency(a)) * a.speed / a.out.sample_rate;
	a.resampled.clear();
	a.resample->flush(a.resampled);
	if (a.stretch) {
		a.stretched.clear();
		a.stretch->process(a.resampled.data(), a.resampled.size() / size_t(channels), a.speed, a.stretched);
		a.stretch->flush(a.stretched);
		std::swap(a.resampled, a.stretched);
	}
	if (a.ambisonics || a.virtualizer) {
		a.binaural.clear();
		if (!a.resampled.empty()) {
			size_t frames = a.resampled.size() / size_t(channels);
			if (a.ambisonics)
				a.ambisonics->process(a.resampled.data(), frames, a.binaural);
			else
				a.virtualizer->process(a.resampled.data(), frames, a.binaural);
		}
		if (a.ambisonics)
			a.ambisonics->flush(a.binaural);
		else
			a.virtualizer->flush(a.binaural);
		if (a.binaural.empty())
			return false;
		mix_binaural(a);
		a.pts = pts;
		return true;
	}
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
	std::shared_ptr<const media_info> info = s.info.load();
	double replay_gain = info ? replay_gain_factor(info->replay_gain, *m_replay_gain.load()) : 1;
	float gain = float(volume * volume * volume * replay_gain);

	delay += m_audio_delay;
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

	// A device of other speakers, or other speaker/headphone settings, takes new mixes and filters.
	// The samples resampled for the old device's rate start over.
	if (a.out != fmt || a.conversion != conversion) {
		if (a.out.sample_rate != fmt.sample_rate || a.conversion.resampler != conversion.resampler || a.conversion.zero_crossings != conversion.zero_crossings || a.conversion.keep_pitch != conversion.keep_pitch)
			a.resample.reset();
		a.mix.reset();
		a.tap_mix.reset();
		a.crossover.reset();
		a.virtualizer.reset();
		a.ambisonics.reset();
		a.crossfeed_filter.reset();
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

		// The first frame after a seek starts the resampler and stateful audio filters over and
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
			if (a.virtualizer)
				a.virtualizer->reset();
			if (a.ambisonics)
				a.ambisonics->reset();
			if (a.crossfeed_filter)
				a.crossfeed_filter->reset();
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

		bool is_ambisonic = s.audio_ambisonic.active();
		int expected_channels = is_ambisonic ? s.audio_ambisonic.total_channels() : int(s.audio_speakers.size());
		int remaining = frame.frames() - q->consumed;
		if (remaining <= 0 || frame.sample_rate <= 0 || frame.channels != expected_channels) {
			s.audio_frames.pop();
			continue;
		}
		if (!a.resample) {
			a.resample = std::make_unique<resampler>(conversion.resampler, frame.channels, conversion.zero_crossings);
			a.stretch = conversion.keep_pitch ? std::make_unique<time_stretch>(frame.channels, fmt.sample_rate) : nullptr;
			a.in_rate = frame.sample_rate;
		}
		// Ambisonics, and surround with headphone virtualization on, play through the HRTF set, which
		// loads on a thread of its own. Until it has, nothing plays.
		bool virtualize = !is_ambisonic && conversion.headphone_virtualization && is_surround_layout(s.audio_speakers);
		std::shared_ptr<const hrtf_set> hrtf;
		if (is_ambisonic || virtualize) {
			m_hrtf.request(conversion.hrtf_path);
			hrtf = m_hrtf.current();
			if (!hrtf)
				return false;
		}

		if (!a.mix || a.in_speakers != s.audio_speakers || a.in_ambisonic != s.audio_ambisonic || a.hrtf != hrtf) {
			speaker_layout stereo = usual_layout(2);
			speaker_layout target = resolve_output_speakers(device_speakers(fmt), conversion.speaker_layout);
			a.in_speakers = s.audio_speakers;
			a.in_ambisonic = s.audio_ambisonic;
			a.hrtf = hrtf;
			a.virtualizer.reset();
			a.ambisonics.reset();
			a.crossover.reset();
			a.crossfeed_filter.reset();

			bool binaural = !is_ambisonic && is_binaural_layout(s.audio_speakers);
			if (is_ambisonic) {
				a.ambisonics = std::make_unique<ambisonic_renderer>(s.audio_ambisonic, *hrtf, fmt.sample_rate);
				mix_options binaural_mix;
				binaural_mix.balance = conversion.balance;
				binaural_mix.mono = conversion.mono;
				a.mix = std::make_unique<channel_mix>(stereo, target, binaural_mix, fmt.sample_rate);
				a.tap_mix = std::make_unique<channel_mix>(stereo, stereo);
			} else if (virtualize) {
				a.virtualizer = std::make_unique<hrtf_virtualizer>(s.audio_speakers, *hrtf, fmt.sample_rate);
				mix_options binaural_mix;
				binaural_mix.balance = conversion.balance;
				binaural_mix.mono = conversion.mono;
				a.mix = std::make_unique<channel_mix>(stereo, target, binaural_mix, fmt.sample_rate);
				a.tap_mix = std::make_unique<channel_mix>(s.audio_speakers, stereo);
			} else {
				if (conversion.subwoofer_crossover > 0)
					a.crossover = std::make_unique<subwoofer_crossover>(target, fmt.sample_rate, conversion.subwoofer_crossover);
				mix_options options = conversion.mix();
				options.bass_to_lfe = a.crossover && a.crossover->active();
				a.mix = std::make_unique<channel_mix>(s.audio_speakers, target, options, fmt.sample_rate);
				mix_options tap_options;
				tap_options.levels = conversion.levels;
				tap_options.prevent_clipping = conversion.prevent_clipping;
				a.tap_mix = std::make_unique<channel_mix>(s.audio_speakers, stereo, tap_options);
				if (!binaural && conversion.crossfeed != crossfeed_level::off && target.size() == 2)
					a.crossfeed_filter = std::make_unique<crossfeed>(conversion.crossfeed, fmt.sample_rate);
			}
		}
		a.speed = m_speed;
		a.resample->set_ratio(double(frame.sample_rate) * (a.stretch ? 1 : a.speed) / fmt.sample_rate);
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

		// The next slice of the frame. Its output plays from where the resampler, the stretch and the
		// convolver stood, which is the input they hold back before the slice.
		int slice = std::min(remaining, std::max(1, int(std::ceil(longest_resampled * frame.sample_rate * a.speed))));
		double output_pts = pts - a.resample->latency() / frame.sample_rate - stretch_latency(a) - double(convolver_latency(a)) * a.speed / fmt.sample_rate;
		a.resampled.clear();
		a.resample->process(frame.samples.data() + size_t(q->consumed) * size_t(frame.channels), size_t(slice), a.resampled);
		if (a.stretch) {
			a.stretched.clear();
			a.stretch->process(a.resampled.data(), a.resampled.size() / size_t(frame.channels), a.speed, a.stretched);
			std::swap(a.resampled, a.stretched);
		}
		q->consumed += slice;
		a.next_pts = pts + double(slice) / frame.sample_rate;
		if (q->consumed >= frame.frames())
			s.audio_frames.pop();
		if (a.resampled.empty())
			continue;

		mix_resampled(a, frame.channels);
		if (a.count == 0)
			continue;
		a.pts = output_pts;
		return true;
	}
}

}
