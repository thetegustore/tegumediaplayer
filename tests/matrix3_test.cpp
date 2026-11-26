// Products, inverses and diagonals of 3x3 matrices

#include "math/matrix3.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/within.hpp"

using namespace tegu;

namespace {

constexpr mat3 sample = {2, -1, 0, 1, 3, -2, 0, 4, 1};

void product_follows_row_times_column() {
	constexpr mat3 other = {1, 0, 2, -1, 1, 0, 3, 2, 1};
	CHECK(multiply(sample, other) == (mat3{3, -1, 4, -8, -1, 0, -1, 6, 1}));
	CHECK(multiply(sample, identity_mat3) == sample);
	CHECK(multiply(identity_mat3, sample) == sample);
}

void matrix_times_vector() {
	CHECK(multiply(sample, vec3{1, 2, 3}) == (vec3{0, 1, 11}));
}

void inverse_undoes_the_matrix() {
	CHECK(test::within(multiply(inverse(sample), sample), identity_mat3, 1e-12));
	CHECK(test::within(multiply(sample, inverse(sample)), identity_mat3, 1e-12));
}

void diagonal_scales_each_axis() {
	CHECK(diagonal({2, 3, 4}) == (mat3{2, 0, 0, 0, 3, 0, 0, 0, 4}));
	CHECK(multiply(diagonal({2, 3, 4}), vec3{1, 1, 1}) == (vec3{2, 3, 4}));
}

}

int main() {
	const test::test_case tests[] = {
		{"product_follows_row_times_column", product_follows_row_times_column},
		{"matrix_times_vector", matrix_times_vector},
		{"inverse_undoes_the_matrix", inverse_undoes_the_matrix},
		{"diagonal_scales_each_axis", diagonal_scales_each_axis},
	};
	return test::run_tests(tests);
}
