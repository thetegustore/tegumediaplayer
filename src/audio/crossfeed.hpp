#pragma once

#include <cstddef>

namespace tegu {

// Bauer stereophonic-to-binaural (bs2b) crossfeed levels for stereo on headphones
enum class crossfeed_level {
	off,
	standard, // 700 Hz, 4.5 dB (bs2b Default)
	cmoy,     // 700 Hz, 6.0 dB (Chu Moy)
	jmeier,   // 650 Hz, 9.5 dB (Jan Meier)
};

// First-order IIR stereo crossfeed filter following Benjamin Bauer's stereophonic-to-binaural
// equations, matching libbs2b's three levels.
class crossfeed {
public:
	crossfeed(crossfeed_level level, int sample_rate);

	bool active() const { return m_level != crossfeed_level::off; }
	crossfeed_level level() const { return m_level; }

	// Filters interleaved stereo frames in place
	void process(float* samples, size_t frames);

	// Clears filter history, such as after a seek
	void reset();

private:
	crossfeed_level m_level = crossfeed_level::off;
	double m_a0_lo = 0;
	double m_b1_lo = 0;
	double m_a0_hi = 1;
	double m_a1_hi = 0;
	double m_b1_hi = 0;
	double m_gain = 1;
	double m_prev[2] = {};
	double m_lo[2] = {};
	double m_hi[2] = {};
};

}
