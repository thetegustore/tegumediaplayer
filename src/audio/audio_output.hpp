#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace tegu {

// The device buffer an output asks for until it is set. Pausing, seeking and volume changes are
// heard after at most the buffer's length.
inline constexpr int default_buffer_milliseconds = 40;

// How an output plays on its device
enum class output_mode {
	shared,    // through the Windows mixer, at the mixer's rate and speakers
	exclusive, // with the device to itself, at the source's rate and speakers where the device takes them
	spatial,   // through Windows' spatial sound, such as Windows Sonic, with a channel for each static object
};

// How the device stores each sample. Shared mode and spatial sound take 32-bit float, and a device in
// exclusive mode takes what it can.
enum class sample_type {
	float32,
	int32,
	int24_in_32, // 24 valid bits at the top of 32
	int24,       // packed in 3 bytes
	int16,
};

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

	// How the output plays on its device now, which may be shared where another mode was asked for
	struct device_detail {
		output_mode mode = output_mode::shared;
		sample_type type = sample_type::float32;

		bool operator==(const device_detail&) const = default;
	};
	virtual device_detail playing_detail() const { return {}; }

	// The most seconds of audio the output asks its source for in one call, such as to fill its
	// whole buffer after a flush. 0 while it has no device open.
	virtual double largest_request() const = 0;

	// Asks the device for a buffer this many seconds long. The device may give a longer one. Outputs
	// that don't play on a device ignore it.
	virtual void set_buffer_length(double /*seconds*/) {}

	// Plays on the device with this endpoint ID, or on the default device for an empty ID or while
	// the device is missing. Outputs that don't play on a device ignore it.
	virtual void set_device(const std::wstring& /*id*/) {}

	// Plays in the mode from now on. A mode the device can't play in plays shared. Outputs that don't
	// play on a device ignore it.
	virtual void set_mode(output_mode /*mode*/) {}

	// The rate and speakers of the audio the source gives, which exclusive mode asks the device for
	// first. A channel mask of 0 has the device's speakers.
	virtual void set_source_format(const format& /*fmt*/) {}
};

}
