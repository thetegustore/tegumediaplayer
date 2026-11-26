#pragma once

#include "support/riff_bytes.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of a mono 16-bit PCM WAV file of the samples at the rate
inline std::string wav_file(uint32_t sample_rate, const std::vector<int16_t>& samples) {
	std::string data;
	for (int16_t sample : samples)
		append_u16(data, uint16_t(sample));
	std::string format;
	append_u16(format, 1); // PCM
	append_u16(format, 1); // channels
	append_u32(format, sample_rate);
	append_u32(format, sample_rate * 2); // bytes per second
	append_u16(format, 2);               // bytes per frame
	append_u16(format, 16);
	return riff_list("RIFF", "WAVE", riff_chunk("fmt ", format) + riff_chunk("data", data));
}

}
