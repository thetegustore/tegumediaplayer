#include "audio/peak_limiter.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

void peak_limiter::process(float* samples, size_t frames, size_t channels, int sample_rate, bool limit) {
	if (!limit) {
		m_gain = 1;
		for (size_t i = 0; i < frames * channels; i++)
			samples[i] = std::clamp(samples[i], -1.0f, 1.0f);
		return;
	}

	// The gain closes 63% of its distance to the target in each release time
	float release = std::exp(-1.0f / (release_seconds * float(sample_rate)));
	for (size_t f = 0; f < frames; f++) {
		float* frame = samples + f * channels;
		float peak = 0;
		for (size_t c = 0; c < channels; c++)
			peak = std::max(peak, std::abs(frame[c]));

		// The gain drops at once to what the frame needs, and rises back slowly
		float target = peak > 1 ? 1 / peak : 1;
		m_gain = target < m_gain ? target : target + (m_gain - target) * release;

		// Rounding can leave a sample a hair past full scale
		for (size_t c = 0; c < channels; c++)
			frame[c] = std::clamp(frame[c] * m_gain, -1.0f, 1.0f);
	}
}

}
