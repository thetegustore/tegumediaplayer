#pragma once

#include <cstddef>

#include <immintrin.h>

namespace tegu {

// Arithmetic over arrays of 32-bit floats, four at a time with SSE, which every x64 processor has.
// The counts are multiples of 8.

inline float horizontal_sum(__m128 v) {
	v = _mm_add_ps(v, _mm_movehl_ps(v, v));
	v = _mm_add_ss(v, _mm_shuffle_ps(v, v, 1));
	return _mm_cvtss_f32(v);
}

// The sum of a[i] * b[i], added up in eight running sums
inline float dot_product(const float* a, const float* b, size_t count) {
	__m128 low = _mm_setzero_ps();
	__m128 high = _mm_setzero_ps();
	for (size_t i = 0; i < count; i += 8) {
		low = _mm_add_ps(low, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i)));
		high = _mm_add_ps(high, _mm_mul_ps(_mm_loadu_ps(a + i + 4), _mm_loadu_ps(b + i + 4)));
	}
	return horizontal_sum(_mm_add_ps(low, high));
}

// Stereo dot product sharing the same weight array w across two channels in one pass
inline void dot_product_2ch(const float* w, const float* x0, const float* x1, size_t count, float& out0, float& out1) {
	__m128 s0_lo = _mm_setzero_ps();
	__m128 s0_hi = _mm_setzero_ps();
	__m128 s1_lo = _mm_setzero_ps();
	__m128 s1_hi = _mm_setzero_ps();
	for (size_t i = 0; i < count; i += 8) {
		__m128 w0 = _mm_loadu_ps(w + i);
		__m128 w1 = _mm_loadu_ps(w + i + 4);
		s0_lo = _mm_add_ps(s0_lo, _mm_mul_ps(w0, _mm_loadu_ps(x0 + i)));
		s0_hi = _mm_add_ps(s0_hi, _mm_mul_ps(w1, _mm_loadu_ps(x0 + i + 4)));
		s1_lo = _mm_add_ps(s1_lo, _mm_mul_ps(w0, _mm_loadu_ps(x1 + i)));
		s1_hi = _mm_add_ps(s1_hi, _mm_mul_ps(w1, _mm_loadu_ps(x1 + i + 4)));
	}
	out0 = horizontal_sum(_mm_add_ps(s0_lo, s0_hi));
	out1 = horizontal_sum(_mm_add_ps(s1_lo, s1_hi));
}

// Fused linear interpolation of weights (low + t * delta) and 1-channel dot product without
// writing interpolated weights to memory
inline float dot_product_interp_1ch(const float* low, const float* delta, float t, const float* x0, size_t count) {
	__m128 vt = _mm_set1_ps(t);
	__m128 s0 = _mm_setzero_ps();
	__m128 s1 = _mm_setzero_ps();
	for (size_t i = 0; i < count; i += 8) {
		__m128 w0 = _mm_add_ps(_mm_loadu_ps(low + i), _mm_mul_ps(vt, _mm_loadu_ps(delta + i)));
		__m128 w1 = _mm_add_ps(_mm_loadu_ps(low + i + 4), _mm_mul_ps(vt, _mm_loadu_ps(delta + i + 4)));
		s0 = _mm_add_ps(s0, _mm_mul_ps(w0, _mm_loadu_ps(x0 + i)));
		s1 = _mm_add_ps(s1, _mm_mul_ps(w1, _mm_loadu_ps(x0 + i + 4)));
	}
	return horizontal_sum(_mm_add_ps(s0, s1));
}

// Fused linear interpolation of weights (low + t * delta) and 2-channel stereo dot product in a
// single pass over memory
inline void dot_product_interp_2ch(const float* low, const float* delta, float t, const float* x0, const float* x1, size_t count, float& out0, float& out1) {
	__m128 vt = _mm_set1_ps(t);
	__m128 s0_lo = _mm_setzero_ps();
	__m128 s0_hi = _mm_setzero_ps();
	__m128 s1_lo = _mm_setzero_ps();
	__m128 s1_hi = _mm_setzero_ps();
	for (size_t i = 0; i < count; i += 8) {
		__m128 w0 = _mm_add_ps(_mm_loadu_ps(low + i), _mm_mul_ps(vt, _mm_loadu_ps(delta + i)));
		__m128 w1 = _mm_add_ps(_mm_loadu_ps(low + i + 4), _mm_mul_ps(vt, _mm_loadu_ps(delta + i + 4)));
		s0_lo = _mm_add_ps(s0_lo, _mm_mul_ps(w0, _mm_loadu_ps(x0 + i)));
		s0_hi = _mm_add_ps(s0_hi, _mm_mul_ps(w1, _mm_loadu_ps(x0 + i + 4)));
		s1_lo = _mm_add_ps(s1_lo, _mm_mul_ps(w0, _mm_loadu_ps(x1 + i)));
		s1_hi = _mm_add_ps(s1_hi, _mm_mul_ps(w1, _mm_loadu_ps(x1 + i + 4)));
	}
	out0 = horizontal_sum(_mm_add_ps(s0_lo, s0_hi));
	out1 = horizontal_sum(_mm_add_ps(s1_lo, s1_hi));
}

// out[i] = low[i] + t * delta[i]
inline void interpolate_delta(const float* low, const float* delta, float t, float* out, size_t count) {
	__m128 factor = _mm_set1_ps(t);
	for (size_t i = 0; i < count; i += 8) {
		_mm_storeu_ps(out + i, _mm_add_ps(_mm_loadu_ps(low + i), _mm_mul_ps(factor, _mm_loadu_ps(delta + i))));
		_mm_storeu_ps(out + i + 4, _mm_add_ps(_mm_loadu_ps(low + i + 4), _mm_mul_ps(factor, _mm_loadu_ps(delta + i + 4))));
	}
}

// out[i] = a[i] + t * (b[i] - a[i])
inline void interpolate(const float* a, const float* b, float t, float* out, size_t count) {
	__m128 factor = _mm_set1_ps(t);
	for (size_t i = 0; i < count; i += 4) {
		__m128 from = _mm_loadu_ps(a + i);
		_mm_storeu_ps(out + i, _mm_add_ps(from, _mm_mul_ps(factor, _mm_sub_ps(_mm_loadu_ps(b + i), from))));
	}
}

// Splits interleaved stereo floats [L0, R0, L1, R1, ...] into separate left and right planes
inline void deinterleave_stereo(const float* interleaved, float* left, float* right, size_t frames) {
	size_t i = 0;
	for (; i + 4 <= frames; i += 4) {
		__m128 a = _mm_loadu_ps(interleaved + i * 2);     // L0 R0 L1 R1
		__m128 b = _mm_loadu_ps(interleaved + i * 2 + 4); // L2 R2 L3 R3
		_mm_storeu_ps(left + i, _mm_shuffle_ps(a, b, _MM_SHUFFLE(2, 0, 2, 0)));
		_mm_storeu_ps(right + i, _mm_shuffle_ps(a, b, _MM_SHUFFLE(3, 1, 3, 1)));
	}
	for (; i < frames; i++) {
		left[i] = interleaved[i * 2];
		right[i] = interleaved[i * 2 + 1];
	}
}

}
