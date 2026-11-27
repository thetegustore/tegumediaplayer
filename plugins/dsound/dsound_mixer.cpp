#include "dsound/dsound_mixer.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <type_traits>

// Read from the x64 dsound.dll of Windows 11 24H2 with Microsoft's public symbols, and checked
// against loopback captures of DirectSound, in the cavestory3d project, whose docs/directsound.md
// describes it.
// The function names below are dsound.dll's.

namespace tegu::dsound {

namespace {

// CAudioSuperMix::APOProcess slides gains over (uint64)(rate * 4.0f) / 1000 frames
constexpr int slide_frames = output_rate * 4 / 1000;

// The most input frames a pass can ask for, at 200000 Hz, and the frames the resampler may read past
// them
constexpr int read_ahead = 4;
constexpr int max_pass_input = pass_frames * 200000 / output_rate + 2 + read_ahead;

// DBToAmpFactor's table: floor(65536 * 10^(tenths / 200)) from -96.4 dB to -0.1 dB, and 65535 for
// 0 dB
uint32_t amp_factor(int32_t millibels) {
	static const std::vector<uint32_t> table = [] {
		std::vector<uint32_t> t(964);
		for (int i = 0; i < 964; i++)
			t[size_t(i)] = uint32_t(std::floor(65536.0 * std::pow(10.0, (i - 964) / 200.0)));
		return t;
	}();
	if (millibels >= 0)
		return 0xFFFF;
	int32_t tenths = (millibels + 5) / 10;
	tenths = tenths < 0 ? std::max(tenths, -964) : -1;
	return table[size_t(tenths + 964)];
}

struct u8_sample {
	using raw = uint8_t;
	static constexpr int silence = 128;

	static int read(const uint8_t* p) { return *p; }
	static float to_float(int raw) { return (float(raw) - 128.0f) * 0.0078125f; }
};

struct s16_sample {
	using raw = int16_t;
	static constexpr int silence = 0;

	static int read(const uint8_t* p) {
		int16_t value;
		std::memcpy(&value, p, sizeof(value));
		return value;
	}
	static float to_float(int raw) { return float(raw) * 3.0517578e-05f; }
};

// The 4-point Lagrange cubic of SRCFromIntGeneralSafe through the frames p0 to p3, at p1 + t
float lagrange(float p0, float p1, float p2, float p3, float t) {
	const float a = (p1 - p2) * 0.5f + (p3 - p0) * 0.16666667f;
	const float b = (p2 + p0) * 0.5f - p1;
	const float c = ((p2 - p0 * 0.33333334f) - p1 * 0.5f) - p3 * 0.16666667f;
	return ((a * t + b) * t + c) * t + p1;
}

// SRCFromInt16MonoSafe past the first frames of a pass works on the raw samples, with the 1/32768
// folded into the constants, which rounds differently
float lagrange_mono16(int r0, int r1, int r2, int r3, float t) {
	const float p0 = float(r0), p1 = float(r1), p2 = float(r2), p3 = float(r3);
	const float a = (p1 - p2) * 1.5258789e-05f + (p3 - p0) * 5.0862630e-06f;
	const float b = (p0 + p2) * 1.5258789e-05f - p1 * 3.0517578e-05f;
	const float c = ((p2 * 3.0517578e-05f - p0 * 1.0172526e-05f) - p1 * 1.5258789e-05f) - p3 * 5.0862630e-06f;
	return ((a * t + b) * t + c) * t + p1 * 3.0517578e-05f;
}

// The weights of the Lanczos kernel with a = 4 for the frames p1 - 3 to p1 + 4 at p1 + t, for t in
// steps of 1 / sinc_phases. Each row sums to 1, so a constant signal stays as it is.
constexpr int sinc_taps = 8;
constexpr int sinc_phases = 4096;

const std::vector<std::array<float, sinc_taps>>& sinc_table() {
	static const std::vector<std::array<float, sinc_taps>> table = [] {
		constexpr double pi = 3.14159265358979323846;
		// Exactly 0 at whole frames but the center, which sin(pi * x) misses by its rounding
		auto sinc = [](double x) { return x == 0 ? 1.0 : x == std::round(x) ? 0.0 : std::sin(pi * x) / (pi * x); };
		std::vector<std::array<float, sinc_taps>> rows(sinc_phases + 1);
		for (int p = 0; p <= sinc_phases; p++) {
			double t = double(p) / sinc_phases;
			double weights[sinc_taps];
			double sum = 0;
			for (int k = 0; k < sinc_taps; k++) {
				double x = double(k - 3) - t;
				weights[k] = std::abs(x) < 4 ? sinc(x) * sinc(x / 4) : 0;
				sum += weights[k];
			}
			for (int k = 0; k < sinc_taps; k++)
				rows[size_t(p)][size_t(k)] = float(weights[k] / sum);
		}
		return rows;
	}();
	return table;
}

}

mixer::mixer(const mixer_settings& settings) : m_settings(settings) {}

size_t mixer::add_sound(std::span<const uint8_t> bytes, sample_format format, int channels, uint32_t sample_rate) {
	assert(channels == 1 || channels == 2);
	const size_t frame_bytes = size_t(channels) * (format == sample_format::s16 ? 2 : 1);
	assert(bytes.size() >= frame_bytes && sample_rate > 0);

	sound_state s;
	s.data = std::make_shared<const std::vector<uint8_t>>(bytes.begin(), bytes.end());
	s.format = format;
	s.channels = channels;
	s.frames = bytes.size() / frame_bytes;
	s.native_rate = sample_rate;
	s.ratio = float(uint32_t(output_rate)) / float(sample_rate);
	update_target(s);
	m_sounds.push_back(std::move(s));
	return m_sounds.size() - 1;
}

void mixer::play(size_t sound, bool loop) {
	sound_state& s = m_sounds[sound];
	if (m_settings.loop_bug && s.want_playing && !s.started)
		return;
	s.want_playing = true;
	s.want_looping = loop;
}

void mixer::stop(size_t sound) {
	m_sounds[sound].want_playing = false;
	m_sounds[sound].started = false;
}

void mixer::set_position(size_t sound, size_t frame) {
	m_sounds[sound].want_position = true;
	m_sounds[sound].want_position_to = frame % m_sounds[sound].frames;
}

void mixer::set_frequency(size_t sound, uint32_t hz) {
	if (hz == 0)
		hz = m_sounds[sound].native_rate;
	if (hz < 100 || hz > 200000)
		return;
	m_sounds[sound].ratio = float(uint32_t(output_rate)) / float(hz);
}

// CDirectSoundSecondaryBuffer::SetVolume and SetPan set new gains only when the value changes
void mixer::set_volume(size_t sound, int32_t volume) {
	sound_state& s = m_sounds[sound];
	if (volume == s.volume)
		return;
	s.volume = std::clamp(volume, -10000, 0);
	update_target(s);
}

void mixer::set_pan(size_t sound, int32_t pan) {
	sound_state& s = m_sounds[sound];
	if (pan == s.pan)
		return;
	s.pan = std::clamp(pan, -10000, 10000);
	update_target(s);
}

void mixer::render(float* out, size_t frames) {
	while (frames > 0) {
		// With high precision every render starts a pass, so the calls before it take effect at its
		// first frame
		if (m_pass_used == m_pass_length)
			mix_pass(m_settings.high_precision ? int(std::min<size_t>(frames, pass_frames)) : pass_frames);

		const size_t chunk = std::min(frames, size_t(m_pass_length - m_pass_used));
		const float* mix = &m_pass_mix[size_t(m_pass_used) * 2];
		for (size_t i = 0; i < chunk * 2; i++)
			out[i] = std::clamp(mix[i], -1.0f, 1.0f);
		m_pass_used += int(chunk);
		frames -= chunk;
		out += chunk * 2;
	}
}

// FillDsVolumePan, then CLeapSecondaryRenderWaveBuffer::SetAttenuation: the pan attenuates the
// other side, and each side's gain is its amplitude factor / 65535 in float. A mono or stereo
// buffer mixes onto stereo with a speaker matrix of exactly 1, so that is the whole gain.
void mixer::update_target(sound_state& s) {
	const int32_t left = s.volume - (s.pan > 0 ? s.pan : 0);
	const int32_t right = s.volume + (s.pan < 0 ? s.pan : 0);
	s.target[0] = float(amp_factor(left)) * 1.5259022e-05f;
	s.target[1] = float(amp_factor(right)) * 1.5259022e-05f;
	s.target_changed = true;
}

// One pass of CAudioSRC: CalcInputFrames, the voice copying that many frames (CSWVoice), then the
// resampler, all in float. Each output frame is the cubic through the input frames n - 3 to n at
// n - 2 + t, so the output trails the newest frame read by 2. The other interpolations read at the
// same point, so they keep the timing.
template <typename Sample, int Channels>
void mixer::resample_pass(sound_state& s, float* out, int frames, interpolation_mode mode) {
	const float step = 1.0f / s.src_ratio;
	float frames_needed = float(frames) * step;
	frames_needed = frames_needed + s.phase;
	frames_needed = frames_needed + float(s.index * Channels) / float(Channels);
	// A pass shorter than 10 ms of a slow sound can end before the frame it started on, and then
	// takes no new frames. Rounding down to 0 instead would skip one.
	const int count = int(std::floor(frames_needed)) + 1;

	// The input, and frames more in case the phase runs past it and for the sinc's frames after the
	// point it reads at, which the resampler then reads from the buffer. Past the end of a one-shot
	// the buffer reads as silence.
	int raw[max_pass_input * Channels];
	for (int k = 0; k < count + read_ahead; k++) {
		size_t frame = s.cursor + size_t(k);
		if (frame >= s.frames && s.looping)
			frame %= s.frames;
		for (int c = 0; c < Channels; c++) {
			if (frame < s.frames)
				raw[k * Channels + c] = Sample::read(s.data->data() + (frame * Channels + size_t(c)) * sizeof(typename Sample::raw));
			else
				raw[k * Channels + c] = Sample::silence;
		}
	}
	auto value = [&](int64_t frame, int c) {
		return frame < 0 ? s.history[history_frames + frame][c] : Sample::to_float(raw[frame * Channels + c]);
	};
	const std::vector<std::array<float, sinc_taps>>& sinc_weights = sinc_table();

	const int64_t whole = int64_t(step);
	const float fraction = step - float(whole);
	int64_t i = s.index;
	float t = s.phase;
	for (int k = 0; k < frames; k++) {
		for (int c = 0; c < Channels; c++) {
			float& o = out[k * Channels + c];
			switch (mode) {
			case interpolation_mode::lagrange:
				if constexpr (std::is_same_v<Sample, s16_sample> && Channels == 1) {
					if (i >= 3) {
						o = lagrange_mono16(raw[i - 3], raw[i - 2], raw[i - 1], raw[i], t);
						break;
					}
				}
				o = lagrange(value(i - 3, c), value(i - 2, c), value(i - 1, c), value(i, c), t);
				break;
			case interpolation_mode::sinc: {
				const std::array<float, sinc_taps>& w = sinc_weights[size_t(t * sinc_phases + 0.5f)];
				float sum = 0;
				for (int tap = 0; tap < sinc_taps; tap++)
					sum += w[size_t(tap)] * value(i - 5 + tap, c);
				o = sum;
				break;
			}
			case interpolation_mode::linear: {
				const float p1 = value(i - 2, c);
				o = p1 + (value(i - 1, c) - p1) * t;
				break;
			}
			case interpolation_mode::nearest:
				o = value(t < 0.5f ? i - 2 : i - 1, c);
				break;
			}
		}
		i += whole;
		t = t + fraction;
		while (t >= 1.0f) {
			t = t + -1.0f;
			i++;
		}
	}
	s.phase = t;
	s.index = i == count ? 0 : -1;

	// The last frames read become the history
	float latest[history_frames][2] = {};
	for (int h = 0; h < history_frames; h++) {
		for (int c = 0; c < Channels; c++)
			latest[h][c] = value(count - history_frames + h, c);
	}
	std::memcpy(s.history, latest, sizeof(latest));

	// The voice moves on by what it gave the resampler. A one-shot that ran out ends after the pass,
	// and its position goes back to 0.
	if (s.looping) {
		s.cursor = (s.cursor + size_t(count)) % s.frames;
	} else if (s.cursor + size_t(count) < s.frames) {
		s.cursor += size_t(count);
	} else {
		s.playing = s.want_playing = s.started = false;
		s.cursor = 0;
	}
}

void mixer::resample(sound_state& s, float* out, int frames) const {
	const interpolation_mode mode = m_settings.interpolation;
	if (s.format == sample_format::s16) {
		if (s.channels == 1)
			resample_pass<s16_sample, 1>(s, out, frames, mode);
		else
			resample_pass<s16_sample, 2>(s, out, frames, mode);
	} else {
		if (s.channels == 1)
			resample_pass<u8_sample, 1>(s, out, frames, mode);
		else
			resample_pass<u8_sample, 2>(s, out, frames, mode);
	}
}

// A pass starts by taking up the calls made since the last one
void mixer::take_up(sound_state& s) {
	s.playing = s.want_playing;
	s.looping = s.want_looping;

	// The first play connects a voice, which goes to the head of the execution list
	if (s.playing && !s.connected) {
		s.connected = true;
		s.connection = ++m_connections;
	}

	// The voice reads on from the new position. What the resampler has read stays in its history and
	// plays out first.
	if (s.want_position) {
		s.want_position = false;
		s.cursor = s.want_position_to;
	}

	s.src_ratio = s.ratio;
}

// CAudioSuperMix::APOProcess: the voice times its gains into the pass's mix. New gains slide from
// the gains before them in the first pass that mixes the voice after the change, except in the
// first pass the voice mixes.
void mixer::apply_gains(sound_state& s, const float* in, int frames, bool accumulate) {
	auto put = [&](int frame, int c, float g) {
		const float x = in[frame * s.channels + (s.channels == 1 ? 0 : c)];
		float& o = m_pass_mix[frame * 2 + c];
		o = accumulate ? g * x + o : g * x;
	};

	if (!s.gain_mixed) {
		std::memcpy(s.gain, s.target, sizeof(s.gain));
		s.target_changed = false;
		s.gain_mixed = true;
	}
	if (s.target_changed) {
		s.target_changed = false;
		if (m_settings.gain_slides) {
			for (int c = 0; c < 2; c++)
				s.slide_step[c] = (s.target[c] - s.gain[c]) / float(slide_frames);
			s.slide_left = slide_frames;
		} else {
			std::memcpy(s.gain, s.target, sizeof(s.gain));
			s.slide_left = 0;
		}
	}

	for (int frame = 0; frame < frames; frame++) {
		for (int c = 0; c < 2; c++) {
			put(frame, c, s.gain[c]);
			if (s.slide_left > 0)
				s.gain[c] = s.gain[c] + s.slide_step[c];
		}
		if (s.slide_left > 0 && --s.slide_left == 0)
			std::memcpy(s.gain, s.target, sizeof(s.gain));
	}
}

void mixer::mix_pass(int frames) {
	for (sound_state& s : m_sounds)
		take_up(s);

	// The execution list: the newest connection first
	m_order.clear();
	for (size_t i = 0; i < m_sounds.size(); i++) {
		if (m_sounds[i].playing)
			m_order.push_back(i);
	}
	std::sort(m_order.begin(), m_order.end(), [&](size_t a, size_t b) { return m_sounds[a].connection > m_sounds[b].connection; });

	float voice[pass_frames * 2];
	bool accumulate = false;
	for (size_t i : m_order) {
		sound_state& s = m_sounds[i];
		s.started = true;
		resample(s, voice, frames);
		apply_gains(s, voice, frames, accumulate);
		accumulate = true;
	}
	if (!accumulate)
		std::fill(m_pass_mix, m_pass_mix + size_t(frames) * 2, 0.0f);
	m_pass_length = frames;
	m_pass_used = 0;
}

}
