#pragma once

#include <cstddef>

#include <immintrin.h>

namespace tegu {

// Arithmetic over arrays of 32-bit floats, four at a time with SSE, which every x64 processor has.
// The counts are multiples of 8.

// The sum of a[i] * b[i], added up in eight running sums
inline float dot_product(const float* a, const float* b, size_t count) {
	__m128 low = _mm_setzero_ps();
	__m128 high = _mm_setzero_ps();
	for (size_t i = 0; i < count; i += 8) {
		low = _mm_add_ps(low, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i)));
		high = _mm_add_ps(high, _mm_mul_ps(_mm_loadu_ps(a + i + 4), _mm_loadu_ps(b + i + 4)));
	}
	__m128 sum = _mm_add_ps(low, high);
	sum = _mm_add_ps(sum, _mm_movehl_ps(sum, sum));
	sum = _mm_add_ss(sum, _mm_shuffle_ps(sum, sum, 1));
	return _mm_cvtss_f32(sum);
}

// out[i] = a[i] + t * (b[i] - a[i])
inline void interpolate(const float* a, const float* b, float t, float* out, size_t count) {
	__m128 factor = _mm_set1_ps(t);
	for (size_t i = 0; i < count; i += 4) {
		__m128 from = _mm_loadu_ps(a + i);
		_mm_storeu_ps(out + i, _mm_add_ps(from, _mm_mul_ps(factor, _mm_sub_ps(_mm_loadu_ps(b + i), from))));
	}
}

}
