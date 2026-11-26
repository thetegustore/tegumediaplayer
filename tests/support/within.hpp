#pragma once

#include "math/matrix3.hpp"

#include <cmath>

namespace tegu::test {

// Whether two computed values agree to within the tolerance
inline bool within(double a, double b, double tolerance) {
	return std::fabs(a - b) <= tolerance;
}

// Whether each element of two matrices agrees to within the tolerance
inline bool within(const mat3& a, const mat3& b, double tolerance) {
	for (size_t i = 0; i < a.size(); i++) {
		if (!within(a[i], b[i], tolerance))
			return false;
	}
	return true;
}

}
