#pragma once

#include "audio/capture_output.hpp"
#include "support/wait.hpp"

#include <cmath>
#include <cstdint>
#include <vector>

namespace tegu::test {

// Waits until the output has played the seconds of audio after what it played so far, which on a
// busy machine takes longer than the seconds
inline bool play_for(const capture_output& output, double seconds) {
	int64_t until = output.played_frames() + std::llround(seconds * output.playing_format().sample_rate);
	return wait_until([&] { return output.played_frames() >= until; });
}

// The next seconds of audio the output plays
inline std::vector<float> record(capture_output& output, double seconds) {
	output.start_recording();
	play_for(output, seconds);
	return output.stop_recording();
}

}
