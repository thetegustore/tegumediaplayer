#pragma once

#include "audio/speaker_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tegu {

// A channel of spatial sound: a speaker and the static audio object of Windows' spatial sound that
// plays it, as an AudioObjectType bit
struct spatial_channel {
	tegu_speaker speaker;
	uint32_t object_type;
};

// The channels for the static objects the spatial sound format renders natively, as an
// AudioObjectType mask, in the order of the speakers' WAVEFORMATEXTENSIBLE bits. Objects without a
// speaker of their own, such as the bottom ones, are left out.
std::vector<spatial_channel> spatial_channels(uint32_t native_object_types);

// The AudioObjectType mask of the channels
uint32_t object_types_of(std::span<const spatial_channel> channels);

// Copies each channel of the interleaved frames into the buffer of its object, in the channels'
// order
void deliver_to_objects(const float* interleaved, size_t frames, std::span<float* const> object_buffers);

}
