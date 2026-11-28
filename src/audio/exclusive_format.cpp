#include "audio/exclusive_format.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace tegu {

namespace {

constexpr sample_type types[] = {sample_type::float32, sample_type::int32, sample_type::int24_in_32, sample_type::int24, sample_type::int16};

// The sample in integer steps of a type with the bits, rounded and clamped to the type's range
int64_t to_integer(float sample, int bits) {
	double scale = double(int64_t(1) << (bits - 1));
	double value = std::nearbyint(double(sample) * scale);
	return int64_t(std::clamp(value, -scale, scale - 1));
}

}

size_t sample_bytes(sample_type type) {
	switch (type) {
	case sample_type::float32:
	case sample_type::int32:
	case sample_type::int24_in_32:
		return 4;
	case sample_type::int24:
		return 3;
	case sample_type::int16:
		return 2;
	}
	return 4;
}

std::optional<device_format> pick_exclusive_format(const audio_output::format& source, const audio_output::format& mixer, const std::function<bool(const device_format&)>& takes) {
	int source_rate = source.sample_rate > 0 ? source.sample_rate : mixer.sample_rate;
	bool source_speakers = source.channel_mask != 0;
	audio_output::format speakers_of_source = {0, source_speakers ? std::popcount(source.channel_mask) : mixer.channels, source_speakers ? source.channel_mask : mixer.channel_mask};
	audio_output::format speakers_of_mixer = {0, mixer.channels, mixer.channel_mask};

	const std::pair<int, audio_output::format> order[] = {
		{source_rate, speakers_of_source},
		{source_rate, speakers_of_mixer},
		{mixer.sample_rate, speakers_of_source},
		{mixer.sample_rate, speakers_of_mixer},
	};
	for (const auto& [rate, speakers] : order) {
		for (sample_type type : types) {
			device_format candidate = {{rate, speakers.channels, speakers.channel_mask}, type};
			if (rate > 0 && candidate.fmt.channels > 0 && takes(candidate))
				return candidate;
		}
	}
	return std::nullopt;
}

void write_samples(const float* in, size_t samples, sample_type type, void* out) {
	auto* bytes = static_cast<uint8_t*>(out);
	switch (type) {
	case sample_type::float32:
		std::memcpy(out, in, samples * sizeof(float));
		return;
	case sample_type::int32:
		for (size_t i = 0; i < samples; i++) {
			auto v = int32_t(to_integer(in[i], 32));
			std::memcpy(bytes + i * 4, &v, 4);
		}
		return;
	case sample_type::int24_in_32:
		for (size_t i = 0; i < samples; i++) {
			auto v = int32_t(uint32_t(to_integer(in[i], 24)) << 8);
			std::memcpy(bytes + i * 4, &v, 4);
		}
		return;
	case sample_type::int24:
		for (size_t i = 0; i < samples; i++) {
			auto v = uint32_t(to_integer(in[i], 24));
			bytes[i * 3] = uint8_t(v);
			bytes[i * 3 + 1] = uint8_t(v >> 8);
			bytes[i * 3 + 2] = uint8_t(v >> 16);
		}
		return;
	case sample_type::int16:
		for (size_t i = 0; i < samples; i++) {
			auto v = int16_t(to_integer(in[i], 16));
			std::memcpy(bytes + i * 2, &v, 2);
		}
		return;
	}
}

}
