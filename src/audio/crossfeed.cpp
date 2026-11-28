#include "audio/crossfeed.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace tegu {

namespace {

constexpr int min_sample_rate = 2000;
constexpr int max_sample_rate = 384000;

struct crossfeed_preset {
	int fcut; // low-pass cutoff frequency in Hz
	int feed; // low-frequency crossfeed level in tenths of a dB
};

crossfeed_preset preset_for(crossfeed_level level) {
	switch (level) {
	case crossfeed_level::standard: return {700, 45};
	case crossfeed_level::cmoy:     return {700, 60};
	case crossfeed_level::jmeier:   return {650, 95};
	case crossfeed_level::off:      break;
	}
	return {0, 0};
}

}

crossfeed::crossfeed(crossfeed_level level, int sample_rate) : m_level(level) {
	if (m_level == crossfeed_level::off)
		return;
	crossfeed_preset p = preset_for(m_level);
	int srate = std::clamp(sample_rate, min_sample_rate, max_sample_rate);

	// Bauer stereophonic-to-binaural filter coefficients (same equations as bs2b 3.1.0)
	double feed_db = double(p.feed) / 10.0;
	double gb_lo = feed_db * -5.0 / 6.0 - 3.0;
	double gb_hi = feed_db / 6.0 - 3.0;
	double g_lo = std::pow(10.0, gb_lo / 20.0);
	double g_hi = 1.0 - std::pow(10.0, gb_hi / 20.0);
	double fc_lo = double(p.fcut);
	double fc_hi = fc_lo * std::pow(2.0, (gb_lo - 20.0 * std::log10(g_hi)) / 12.0);

	double x_lo = std::exp(-2.0 * std::numbers::pi * fc_lo / double(srate));
	m_b1_lo = x_lo;
	m_a0_lo = g_lo * (1.0 - x_lo);

	double x_hi = std::exp(-2.0 * std::numbers::pi * fc_hi / double(srate));
	m_b1_hi = x_hi;
	m_a0_hi = 1.0 - g_hi * (1.0 - x_hi);
	m_a1_hi = -x_hi;

	m_gain = 1.0 / (1.0 - g_hi + g_lo);
}

void crossfeed::process(float* samples, size_t frames) {
	if (m_level == crossfeed_level::off || frames == 0)
		return;
	for (size_t i = 0; i < frames; i++) {
		double in0 = double(samples[i * 2]);
		double in1 = double(samples[i * 2 + 1]);

		m_lo[0] = m_a0_lo * in0 + m_b1_lo * m_lo[0];
		m_lo[1] = m_a0_lo * in1 + m_b1_lo * m_lo[1];

		m_hi[0] = m_a0_hi * in0 + m_a1_hi * m_prev[0] + m_b1_hi * m_hi[0];
		m_hi[1] = m_a0_hi * in1 + m_a1_hi * m_prev[1] + m_b1_hi * m_hi[1];

		m_prev[0] = in0;
		m_prev[1] = in1;

		// Unlike bs2b, which clips at full scale, samples past it pass on, since the volume and the
		// limiter come after
		samples[i * 2] = float((m_hi[0] + m_lo[1]) * m_gain);
		samples[i * 2 + 1] = float((m_hi[1] + m_lo[0]) * m_gain);
	}
}

void crossfeed::reset() {
	m_prev[0] = m_prev[1] = 0;
	m_lo[0] = m_lo[1] = 0;
	m_hi[0] = m_hi[1] = 0;
}

}
