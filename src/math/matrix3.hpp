#pragma once

// 3x3 matrices and 3-vectors of doubles, for color space conversions

#include <array>
#include <cassert>

namespace tegu {

// Row-major: element (row, column) is at index row * 3 + column
using mat3 = std::array<double, 9>;
using vec3 = std::array<double, 3>;

inline constexpr mat3 identity_mat3 = {1, 0, 0, 0, 1, 0, 0, 0, 1};

constexpr mat3 multiply(const mat3& a, const mat3& b) {
	mat3 out = {};
	for (int r = 0; r < 3; r++) {
		for (int c = 0; c < 3; c++)
			out[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
	}
	return out;
}

constexpr vec3 multiply(const mat3& m, const vec3& v) {
	return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}

// The matrix must be invertible.
constexpr mat3 inverse(const mat3& m) {
	double a = m[4] * m[8] - m[5] * m[7];
	double b = m[5] * m[6] - m[3] * m[8];
	double c = m[3] * m[7] - m[4] * m[6];
	double det = m[0] * a + m[1] * b + m[2] * c;
	assert(det != 0);
	return {
		a / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
		b / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
		c / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det,
	};
}

// The matrix with the given values on its diagonal
constexpr mat3 diagonal(const vec3& v) {
	return {v[0], 0, 0, 0, v[1], 0, 0, 0, v[2]};
}

}
