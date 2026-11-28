#include "audio/spatial_objects.hpp"

#include <windows.h>
#include <spatialaudioclient.h>

namespace tegu {

namespace {

// Each speaker with an object of its own, in the order of the WAVEFORMATEXTENSIBLE bits
constexpr spatial_channel objects[] = {
	{TEGU_SPEAKER_FRONT_LEFT, AudioObjectType_FrontLeft},
	{TEGU_SPEAKER_FRONT_RIGHT, AudioObjectType_FrontRight},
	{TEGU_SPEAKER_FRONT_CENTER, AudioObjectType_FrontCenter},
	{TEGU_SPEAKER_LOW_FREQUENCY, AudioObjectType_LowFrequency},
	{TEGU_SPEAKER_BACK_LEFT, AudioObjectType_BackLeft},
	{TEGU_SPEAKER_BACK_RIGHT, AudioObjectType_BackRight},
	{TEGU_SPEAKER_BACK_CENTER, AudioObjectType_BackCenter},
	{TEGU_SPEAKER_SIDE_LEFT, AudioObjectType_SideLeft},
	{TEGU_SPEAKER_SIDE_RIGHT, AudioObjectType_SideRight},
	{TEGU_SPEAKER_TOP_FRONT_LEFT, AudioObjectType_TopFrontLeft},
	{TEGU_SPEAKER_TOP_FRONT_RIGHT, AudioObjectType_TopFrontRight},
	{TEGU_SPEAKER_TOP_BACK_LEFT, AudioObjectType_TopBackLeft},
	{TEGU_SPEAKER_TOP_BACK_RIGHT, AudioObjectType_TopBackRight},
};

}

std::vector<spatial_channel> spatial_channels(uint32_t native_object_types) {
	std::vector<spatial_channel> channels;
	for (const spatial_channel& c : objects) {
		if (native_object_types & c.object_type)
			channels.push_back(c);
	}
	return channels;
}

uint32_t object_types_of(std::span<const spatial_channel> channels) {
	uint32_t mask = 0;
	for (const spatial_channel& c : channels)
		mask |= c.object_type;
	return mask;
}

void deliver_to_objects(const float* interleaved, size_t frames, std::span<float* const> object_buffers) {
	size_t channels = object_buffers.size();
	for (size_t c = 0; c < channels; c++) {
		float* to = object_buffers[c];
		for (size_t i = 0; i < frames; i++)
			to[i] = interleaved[i * channels + c];
	}
}

}
