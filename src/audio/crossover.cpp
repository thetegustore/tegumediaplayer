#include "audio/crossover.hpp"

#include <tegu/layouts.h>

namespace tegu {

namespace {

bool is_lfe(tegu_speaker s) {
	return s == TEGU_SPEAKER_LOW_FREQUENCY || s == TEGU_SPEAKER_LOW_FREQUENCY_2;
}

}

lr4_crossover::lr4_crossover(double cutoff_hz, double sample_rate) {
	biquad lp = biquad::lowpass(cutoff_hz, sample_rate);
	biquad hp = biquad::highpass(cutoff_hz, sample_rate);
	m_low = {lp, lp};
	m_high = {hp, hp};
}

void lr4_crossover::split(double sample, double& low, double& high) {
	low = m_low[1].process(m_low[0].process(sample));
	high = m_high[1].process(m_high[0].process(sample));
}

void lr4_crossover::reset() {
	for (biquad& b : m_low)
		b.reset();
	for (biquad& b : m_high)
		b.reset();
}

subwoofer_crossover::subwoofer_crossover(std::span<const tegu_speaker> speakers, int sample_rate, double cutoff_hz)
	: m_channels(speakers.size()) {
	if (!(cutoff_hz > 0) || sample_rate <= 0 || cutoff_hz >= 0.45 * double(sample_rate))
		return;

	biquad lp = biquad::lowpass(cutoff_hz, double(sample_rate));
	biquad hp = biquad::highpass(cutoff_hz, double(sample_rate));
	biquad ap = biquad::allpass(cutoff_hz, double(sample_rate));
	m_low = {lp, lp};

	for (size_t i = 0; i < speakers.size(); i++) {
		if (!has_position(speakers[i]))
			continue;
		if (is_lfe(speakers[i]))
			m_lfes.push_back({i, ap});
		else
			m_mains.push_back({i, {hp, hp}});
	}
	m_active = !m_mains.empty() && !m_lfes.empty();
}

void subwoofer_crossover::process(float* samples, size_t frames) {
	if (!m_active)
		return;
	double lfe_share = 1.0 / double(m_lfes.size());
	for (size_t f = 0; f < frames; f++) {
		float* frame = samples + f * m_channels;
		double bass_in = 0;
		for (main_channel& ch : m_mains) {
			double x = frame[ch.index];
			bass_in += x;
			frame[ch.index] = float(ch.high[1].process(ch.high[0].process(x)));
		}
		double bass = m_low[1].process(m_low[0].process(bass_in)) * lfe_share;
		for (lfe_channel& ch : m_lfes)
			frame[ch.index] = float(ch.allpass.process(frame[ch.index]) + bass);
	}
}

void subwoofer_crossover::reset() {
	for (main_channel& ch : m_mains) {
		ch.high[0].reset();
		ch.high[1].reset();
	}
	for (lfe_channel& ch : m_lfes)
		ch.allpass.reset();
	m_low[0].reset();
	m_low[1].reset();
}

}
