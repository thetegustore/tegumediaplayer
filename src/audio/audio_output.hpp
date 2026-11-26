#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace tegu {

// Where the player's audio goes. An output asks its source for interleaved 32-bit float samples on
// a thread of its own, at the pace it plays them.
class audio_output {
public:
	struct format {
		int sample_rate = 0;
		int channels = 0;
		uint32_t channel_mask = 0; // speaker positions, as in WAVEFORMATEXTENSIBLE

		bool operator==(const format&) const = default;
	};

	// Fills frames of interleaved samples. Delay is how many seconds of audio the output will play
	// before the first sample written now.
	using source = std::function<void(float* out, uint32_t frames, const format& fmt, double delay)>;

	virtual ~audio_output() = default;

	// Replaces the source and discards audio the output still holds. After this returns, the old
	// source is no longer running and won't be called again.
	virtual void set_source(source src) = 0;

	// Pausing keeps the output's buffered audio for when playback resumes.
	virtual void set_paused(bool paused) = 0;

	// Discards the audio the output still holds.
	virtual void flush() = 0;

	// The format the output plays now, the same one it passes to its source. All zero while it has
	// no device open.
	virtual format playing_format() const = 0;

	// Plays on the device with this endpoint ID, or on the default device for an empty ID or while
	// the device is missing. Outputs that don't play on a device ignore it.
	virtual void set_device(const std::wstring& /*id*/) {}
};

}
