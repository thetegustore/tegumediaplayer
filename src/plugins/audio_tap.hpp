#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <windows.h>

namespace tegu {

// The audio the player plays, in shared memory, for visualizers in plugin processes. The player
// writes what it sends to the audio device with the time it plays at, and a plugin process reads what
// plays at a moment. Times are in clock_time(), which is the same in every process.
//
// One thread writes and any number of threads in other processes read. A read that overlaps a write
// tries again.
class audio_tap {
public:
	// The audio keeps the left and the right speaker
	static constexpr uint32_t channels = 2;

	// The most frames a read can give, and the frames the tap keeps
	static constexpr uint32_t capacity = 1 << 16;

	// Makes the tap's memory under the name. Returns null when it can't be made.
	static std::unique_ptr<audio_tap> create(const std::wstring& name);

	// Opens a tap another process made. Returns null when there is none under the name.
	static std::unique_ptr<audio_tap> open(const std::wstring& name);

	~audio_tap();

	audio_tap(const audio_tap&) = delete;
	audio_tap& operator=(const audio_tap&) = delete;

	// Adds frames of interleaved samples with the channel count, which start to play at the time. Null
	// samples add silence. Channels past the first two are left out, and one channel plays on both
	// speakers. Time between the frames written before and these fills with silence. A new sample
	// rate starts the tap over.
	void write(const float* samples, uint32_t frames, uint32_t source_channels, uint32_t sample_rate, double start_time);

	// Fills out with the frames that end at the time, as interleaved left and right samples, so the
	// last frame is the one that plays at the time. Silence fills what the tap doesn't hold. Returns
	// the sample rate of the frames. Returns 0 with silence when nothing was written yet, or when
	// writes kept overlapping the read. At most capacity frames.
	uint32_t read(double time, float* out, uint32_t frames) const;

	// The sample rate of the latest frames, or 0 before the first write. A write may change it at once,
	// and read() returns the rate of the frames it gives.
	uint32_t sample_rate() const;

private:
	struct header;

	audio_tap() = default;

	HANDLE m_mapping = nullptr;
	header* m_header = nullptr;
	float* m_samples = nullptr;
};

}
