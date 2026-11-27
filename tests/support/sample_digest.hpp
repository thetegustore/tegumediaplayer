#pragma once

#include <cstdint>
#include <cstring>
#include <span>

namespace tegu::test {

// FNV-1a over the bits of float samples, for comparing a decode with one recorded earlier. Pass the
// result of the last call to continue over more samples.
inline uint64_t sample_digest(std::span<const float> samples, uint64_t hash = 14695981039346656037ull) {
	for (float s : samples) {
		uint32_t bits;
		std::memcpy(&bits, &s, 4);
		for (int b = 0; b < 4; b++) {
			hash ^= (bits >> (8 * b)) & 0xff;
			hash *= 1099511628211ull;
		}
	}
	return hash;
}

}
