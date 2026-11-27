// Where the shaders read chroma for each chroma location and subsampling

#include "video/chroma_siting.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/within.hpp"

using namespace tegu;

namespace {

bool matches(const chroma_transform& t, std::array<float, 2> scale, std::array<float, 2> offset) {
	for (size_t axis = 0; axis < 2; axis++) {
		if (!test::within(t.scale[axis], scale[axis], 1e-6) || !test::within(t.offset[axis], offset[axis], 1e-6))
			return false;
	}
	return true;
}

void center_reads_chroma_where_luma_is() {
	chroma_transform t = chroma_siting(h273::chroma_location::center, 1, 1, {8, 8}, {4, 4});
	CHECK(matches(t, {1, 1}, {0, 0}));
}

void left_moves_chroma_half_a_luma_texel_right() {
	chroma_transform t = chroma_siting(h273::chroma_location::left, 1, 1, {8, 8}, {4, 4});
	CHECK(matches(t, {1, 1}, {0.5f / 8, 0}));
}

void unspecified_is_left() {
	CHECK(chroma_siting(h273::chroma_location::unspecified, 1, 1, {8, 8}, {4, 4}) == chroma_siting(h273::chroma_location::left, 1, 1, {8, 8}, {4, 4}));
}

void top_left_moves_chroma_on_both_axes() {
	chroma_transform t = chroma_siting(h273::chroma_location::top_left, 1, 1, {8, 8}, {4, 4});
	CHECK(matches(t, {1, 1}, {0.5f / 8, 0.5f / 8}));
}

void axes_without_subsampling_ignore_the_location() {
	CHECK(matches(chroma_siting(h273::chroma_location::top_left, 0, 0, {8, 8}, {8, 8}), {1, 1}, {0, 0}));
	CHECK(matches(chroma_siting(h273::chroma_location::left, 1, 0, {8, 8}, {4, 8}), {1, 1}, {0.5f / 8, 0}));
}

void odd_sizes_map_the_last_luma_texel() {
	// Luma texel 4 of 5 sits at chroma sample 1.75 of 3 for centered chroma
	chroma_transform t = chroma_siting(h273::chroma_location::center, 1, 1, {5, 5}, {3, 3});
	float luma = 4.5f / 5;
	CHECK(test::within(luma * t.scale[0] + t.offset[0], 2.25 / 3, 1e-6));
}

}

int main() {
	const test::test_case tests[] = {
		{"center_reads_chroma_where_luma_is", center_reads_chroma_where_luma_is},
		{"left_moves_chroma_half_a_luma_texel_right", left_moves_chroma_half_a_luma_texel_right},
		{"unspecified_is_left", unspecified_is_left},
		{"top_left_moves_chroma_on_both_axes", top_left_moves_chroma_on_both_axes},
		{"axes_without_subsampling_ignore_the_location", axes_without_subsampling_ignore_the_location},
		{"odd_sizes_map_the_last_luma_texel", odd_sizes_map_the_last_luma_texel},
	};
	return test::run_tests(tests);
}
