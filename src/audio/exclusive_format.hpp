#pragma once

#include "audio/audio_output.hpp"

#include <cstddef>
#include <functional>
#include <optional>

namespace tegu {

// How a device in exclusive mode stores each sample, as the device takes them in shared mode's place
enum class sample_type {
	float32,
	int32,
	int24_in_32, // 24 valid bits at the top of 32
	int24,       // packed in 3 bytes
	int16,
};

// The bytes a sample of the type takes
size_t sample_bytes(sample_type type);

// A format a device may take in exclusive mode
struct device_format {
	audio_output::format fmt;
	sample_type type = sample_type::float32;

	bool operator==(const device_format&) const = default;
};

// The first format the device takes, of the source's rate and speakers first, then the source's rate
// with the mixer's speakers, the mixer's rate with the source's speakers, and the mixer's own. Each
// goes through the sample types from the most precise. A source format of no rate or no channel mask
// leaves its part to the mixer's. None when the device takes none of them.
std::optional<device_format> pick_exclusive_format(const audio_output::format& source, const audio_output::format& mixer, const std::function<bool(const device_format&)>& takes);

// Writes the float samples in the type, rounded to the nearest step and clamped to full scale
void write_samples(const float* in, size_t samples, sample_type type, void* out);

}
