// Exclusive mode's format, against a fake device: the order the formats are asked in, the fallback to
// a format the device takes, and the samples written in each type

#include "audio/exclusive_format.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <cstdint>
#include <cstring>
#include <vector>

using namespace tegu;

namespace {

constexpr uint32_t stereo_mask = 0x3;
constexpr uint32_t surround_51_mask = 0x3F;

const audio_output::format source = {44100, 6, surround_51_mask};
const audio_output::format mixer = {48000, 2, stereo_mask};

// The formats a fake device was asked about, in order
struct fake_device {
	std::vector<device_format> asked;
	std::function<bool(const device_format&)> rule;

	std::optional<device_format> pick(const audio_output::format& from) {
		return pick_exclusive_format(from, mixer, [&](const device_format& f) {
			asked.push_back(f);
			return rule(f);
		});
	}
};

// A device that takes the file's format is asked for it first, in the most precise type
void the_source_format_comes_first() {
	fake_device device{{}, [](const device_format&) { return true; }};
	std::optional<device_format> picked = device.pick(source);
	CHECK(picked && picked->fmt == source && picked->type == sample_type::float32);
	CHECK(device.asked.size() == 1);
}

// A device of 16-bit stereo at 48 kHz gets that after the source's rate and speakers in every type
void a_device_falls_back_to_a_format_it_takes() {
	fake_device device{{}, [](const device_format& f) { return f.fmt == mixer && f.type == sample_type::int16; }};
	std::optional<device_format> picked = device.pick(source);
	CHECK(picked && picked->fmt == mixer && picked->type == sample_type::int16);
	CHECK(device.asked.size() == 4 * 5);
	CHECK(device.asked.front().fmt == source);
	CHECK(device.asked[5].fmt.sample_rate == 44100 && device.asked[5].fmt.channel_mask == stereo_mask);
	CHECK(device.asked[10].fmt.sample_rate == 48000 && device.asked[10].fmt.channel_mask == surround_51_mask);

	fake_device none{{}, [](const device_format&) { return false; }};
	CHECK(!none.pick(source));
}

// A source of no speakers, such as ambisonics, takes the mixer's
void a_source_without_speakers_takes_the_mixers() {
	fake_device device{{}, [](const device_format&) { return true; }};
	std::optional<device_format> picked = device.pick({96000, 16, 0});
	CHECK(picked && picked->fmt.sample_rate == 96000 && picked->fmt.channels == 2 && picked->fmt.channel_mask == stereo_mask);
}

void each_type_writes_its_steps() {
	const float in[] = {0, 0.5f, -1, 1, 2};
	int16_t s16[5];
	write_samples(in, 5, sample_type::int16, s16);
	CHECK(s16[0] == 0 && s16[1] == 16384 && s16[2] == -32768 && s16[3] == 32767 && s16[4] == 32767);

	int32_t s24_32[5];
	write_samples(in, 5, sample_type::int24_in_32, s24_32);
	CHECK(s24_32[1] == (4194304 << 8) && s24_32[2] == int32_t(0x80000000u) && s24_32[3] == (8388607 << 8));

	uint8_t s24[15];
	write_samples(in, 5, sample_type::int24, s24);
	CHECK(s24[3] == 0x00 && s24[4] == 0x00 && s24[5] == 0x40); // 0.5 is 0x400000
	CHECK(s24[6] == 0x00 && s24[7] == 0x00 && s24[8] == 0x80); // -1 is 0x800000

	int32_t s32[5];
	write_samples(in, 5, sample_type::int32, s32);
	CHECK(s32[1] == 1073741824 && s32[2] == INT32_MIN && s32[3] == INT32_MAX);

	float f32[5];
	write_samples(in, 5, sample_type::float32, f32);
	CHECK(std::memcmp(f32, in, sizeof(in)) == 0);
}

}

int main() {
	const test::test_case tests[] = {
		{"the_source_format_comes_first", the_source_format_comes_first},
		{"a_device_falls_back_to_a_format_it_takes", a_device_falls_back_to_a_format_it_takes},
		{"a_source_without_speakers_takes_the_mixers", a_source_without_speakers_takes_the_mixers},
		{"each_type_writes_its_steps", each_type_writes_its_steps},
	};
	return test::run_tests(tests);
}
