// Spatial sound against a fake client: the channels of the static objects a format renders, and a 5.1
// file mixed to them, each of whose speakers lands in the buffer of its own object

#include "audio/channel_mix.hpp"
#include "audio/spatial_objects.hpp"

#include <tegu/layouts.h>

#include <windows.h>
#include <spatialaudioclient.h>

#include "support/check.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <vector>

using namespace tegu;

namespace {

// Windows Sonic for Headphones renders 7.1.4 natively
constexpr uint32_t sonic = AudioObjectType_FrontLeft | AudioObjectType_FrontRight | AudioObjectType_FrontCenter | AudioObjectType_LowFrequency |
	AudioObjectType_SideLeft | AudioObjectType_SideRight | AudioObjectType_BackLeft | AudioObjectType_BackRight | AudioObjectType_TopFrontLeft |
	AudioObjectType_TopFrontRight | AudioObjectType_TopBackLeft | AudioObjectType_TopBackRight | AudioObjectType_BottomFrontLeft;

void the_channels_follow_the_speaker_bits() {
	std::vector<spatial_channel> channels = spatial_channels(sonic);
	speaker_layout speakers;
	for (const spatial_channel& c : channels)
		speakers.push_back(c.speaker);
	CHECK(speakers == speaker_layout(layouts::surround_7_1_4.begin(), layouts::surround_7_1_4.end()));
	CHECK(object_types_of(channels) == (sonic & ~uint32_t(AudioObjectType_BottomFrontLeft)));
	CHECK(layouts::channel_mask(speakers) != 0);
}

// Each speaker of 5.1 plays its own number on its object, and the objects 5.1 lacks stay silent
void each_file_position_plays_on_its_static_object() {
	std::vector<spatial_channel> channels = spatial_channels(sonic);
	speaker_layout out;
	for (const spatial_channel& c : channels)
		out.push_back(c.speaker);
	speaker_layout in(layouts::surround_5_1_side.begin(), layouts::surround_5_1_side.end());
	channel_mix mix(in, out);

	constexpr size_t frames = 64;
	std::vector<float> file(frames * in.size());
	for (size_t i = 0; i < frames; i++) {
		for (size_t c = 0; c < in.size(); c++)
			file[i * in.size() + c] = float(c + 1) / 10;
	}
	std::vector<float> mixed(frames * out.size());
	mix.apply(file.data(), frames, mixed.data());

	// The fake client's buffer of each object
	std::vector<std::vector<float>> objects(channels.size(), std::vector<float>(frames, -1));
	std::vector<float*> buffers;
	for (std::vector<float>& o : objects)
		buffers.push_back(o.data());
	deliver_to_objects(mixed.data(), frames, buffers);

	for (size_t o = 0; o < channels.size(); o++) {
		auto at = std::find(in.begin(), in.end(), channels[o].speaker);
		float expected = at == in.end() ? 0 : float(at - in.begin() + 1) / 10;
		bool all = true;
		for (float s : objects[o])
			all = all && s == expected;
		CHECK(all);
	}
}

}

int main() {
	const test::test_case tests[] = {
		{"the_channels_follow_the_speaker_bits", the_channels_follow_the_speaker_bits},
		{"each_file_position_plays_on_its_static_object", each_file_position_plays_on_its_static_object},
	};
	return test::run_tests(tests);
}
