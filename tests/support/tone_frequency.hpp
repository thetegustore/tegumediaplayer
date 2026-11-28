#pragma once

#include <cstddef>
#include <vector>

namespace tegu::test {

// The frequency of a tone in one channel of interleaved samples, in Hz, from its rising zero
// crossings, each placed between two samples by linear interpolation. 0 when the tone crosses fewer
// than twice.
inline double tone_frequency(const std::vector<float>& samples, size_t channels, size_t channel, int sample_rate) {
	double first = -1, last = -1;
	int crossings = 0;
	for (size_t i = channels + channel; i < samples.size(); i += channels) {
		float before = samples[i - channels], after = samples[i];
		if (before < 0 && after >= 0) {
			double at = double(i / channels - 1) + double(before) / double(before - after);
			if (first < 0)
				first = at;
			last = at;
			crossings++;
		}
	}
	return crossings < 2 ? 0 : double(crossings - 1) * sample_rate / (last - first);
}

}
