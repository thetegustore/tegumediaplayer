#pragma once

#include <cstddef>

namespace tegu {

// Keeps interleaved float samples within full scale, which the Windows audio engine needs: above
// it, the engine or a driver's effects turn the whole stream down or mute it.
//
// When the limiter is on, a frame louder than full scale lowers the gain of all channels at once so
// that its peak lands on full scale, and the gain recovers over the release time. When it is off,
// samples past full scale are cut off at it.
class peak_limiter {
public:
	static constexpr float release_seconds = 0.1f;

	void process(float* samples, size_t frames, size_t channels, int sample_rate, bool limit);

	// Starts over at full gain, such as after a seek
	void reset() { m_gain = 1; }

private:
	float m_gain = 1;
};

}
