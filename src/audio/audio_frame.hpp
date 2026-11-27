#pragma once

#include <vector>

namespace tegu {

// Decoded audio as interleaved 32-bit float samples
struct audio_frame {
	std::vector<float> samples;
	int sample_rate = 0;
	int channels = 0;

	int frames() const { return channels > 0 ? int(samples.size() / size_t(channels)) : 0; }

	// Drops the samples and keeps their memory for the next frame
	void clear() { samples.clear(); }
};

}
