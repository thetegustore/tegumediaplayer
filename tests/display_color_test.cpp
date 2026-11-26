// Gamut matrices, stream peaks and the conversion each kind of frame gets

#include "video/display_color.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/within.hpp"

using namespace tegu;

namespace {

double pq(double nits) {
	return av_csp_trc_func_from_id(AVCOL_TRC_SMPTE2084)(nits);
}

// The published matrices have four decimals
constexpr double published = 0.6e-4;

void bt2020_to_bt709_matches_bt2407() {
	CHECK(test::within(gamut_matrix(AVCOL_PRI_BT2020, AVCOL_PRI_BT709), {1.6605, -0.5876, -0.0728, -0.1246, 1.1329, -0.0083, -0.0182, -0.1006, 1.1187}, published));
}

void bt709_to_bt2020_matches_bt2087() {
	CHECK(test::within(gamut_matrix(AVCOL_PRI_BT709, AVCOL_PRI_BT2020), {0.6274, 0.3293, 0.0433, 0.0691, 0.9195, 0.0114, 0.0164, 0.0880, 0.8956}, published));
}

void white_stays_white_between_white_points() {
	// DCI-P3 has its own white point, which adaptation moves onto D65
	mat3 m = gamut_matrix(AVCOL_PRI_SMPTE431, AVCOL_PRI_BT709);
	for (int row = 0; row < 3; row++)
		CHECK(test::within(m[row * 3] + m[row * 3 + 1] + m[row * 3 + 2], 1, 1e-9));
	CHECK(!test::within(m, gamut_matrix(AVCOL_PRI_SMPTE432, AVCOL_PRI_BT709), 1e-3));
}

void same_or_unknown_primaries_give_identity() {
	CHECK(gamut_matrix(AVCOL_PRI_BT709, AVCOL_PRI_BT709) == identity_mat3);
	CHECK(gamut_matrix(AVCOL_PRI_UNSPECIFIED, AVCOL_PRI_BT709) == identity_mat3);
}

void peak_comes_from_content_light_level_then_mastering_display() {
	av::frame_ptr frame(av_frame_alloc());
	CHECK(describe_color(frame.get()).peak == 0);

	AVMasteringDisplayMetadata* mastering = av_mastering_display_metadata_create_side_data(frame.get());
	mastering->has_luminance = 1;
	mastering->max_luminance = {4000, 1};
	CHECK(describe_color(frame.get()).peak == 4000);

	AVContentLightMetadata* light = av_content_light_metadata_create_side_data(frame.get());
	light->MaxCLL = 1200;
	CHECK(describe_color(frame.get()).peak == 1200);
}

void sdr_bt709_on_sdr_is_shown_as_encoded() {
	color_conversion c = plan_conversion({AVCOL_TRC_BT709, AVCOL_PRI_BT709}, {});
	CHECK(c.transfer == color_conversion::as_is);
	CHECK(plan_conversion({}, {}).transfer == color_conversion::as_is);
}

void sdr_with_other_primaries_goes_through_linear_light() {
	color_conversion c = plan_conversion({AVCOL_TRC_SMPTE170M, AVCOL_PRI_SMPTE170M}, {});
	CHECK(c.transfer == color_conversion::gamma);
	CHECK(c.tone_source == c.tone_target);
}

void pq_on_sdr_maps_its_peak_to_sdr_white() {
	color_conversion c = plan_conversion({AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT2020, 4000}, {});
	CHECK(c.transfer == color_conversion::pq);
	CHECK(test::within(c.tone_source, pq(4000), 1e-6));
	CHECK(test::within(c.tone_target, pq(default_sdr_white_nits), 1e-6));
	CHECK(test::within(c.gamut[0], 1.6605, published));

	// Without a declared peak
	CHECK(test::within(plan_conversion({AVCOL_TRC_SMPTE2084}, {}).tone_source, pq(1000), 1e-6));
}

void pq_on_hdr_stays_bt2020_and_maps_to_the_display_peak() {
	color_conversion c = plan_conversion({AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT2020, 4000}, {true, 600});
	CHECK(c.gamut == (std::array<float, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
	CHECK(test::within(c.tone_target, pq(600), 1e-6));
}

void hdr_brightness_scales_hdr_video_and_its_peak() {
	display_output dimmed = {.hdr = true, .peak = 600, .hdr_brightness = 0.5};
	color_conversion c = plan_conversion({AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT2020, 4000}, dimmed);
	CHECK(c.brightness == 0.5f);
	CHECK(test::within(c.tone_source, pq(2000), 1e-6));

	// SDR output, and SDR video on HDR output, don't change
	CHECK(plan_conversion({AVCOL_TRC_SMPTE2084}, {.hdr_brightness = 0.5}).brightness == 1);
	CHECK(plan_conversion({AVCOL_TRC_BT709}, dimmed).brightness == 1);
}

void hlg_on_hdr_is_shown_for_the_display_peak() {
	color_conversion c = plan_conversion({AVCOL_TRC_ARIB_STD_B67, AVCOL_PRI_BT2020}, {true, 600});
	CHECK(c.transfer == color_conversion::hlg);
	CHECK(c.hlg_peak == 600);
	CHECK(c.tone_source == c.tone_target);
}

}

int main() {
	const test::test_case tests[] = {
		{"bt2020_to_bt709_matches_bt2407", bt2020_to_bt709_matches_bt2407},
		{"bt709_to_bt2020_matches_bt2087", bt709_to_bt2020_matches_bt2087},
		{"white_stays_white_between_white_points", white_stays_white_between_white_points},
		{"same_or_unknown_primaries_give_identity", same_or_unknown_primaries_give_identity},
		{"peak_comes_from_content_light_level_then_mastering_display", peak_comes_from_content_light_level_then_mastering_display},
		{"sdr_bt709_on_sdr_is_shown_as_encoded", sdr_bt709_on_sdr_is_shown_as_encoded},
		{"sdr_with_other_primaries_goes_through_linear_light", sdr_with_other_primaries_goes_through_linear_light},
		{"pq_on_sdr_maps_its_peak_to_sdr_white", pq_on_sdr_maps_its_peak_to_sdr_white},
		{"pq_on_hdr_stays_bt2020_and_maps_to_the_display_peak", pq_on_hdr_stays_bt2020_and_maps_to_the_display_peak},
		{"hdr_brightness_scales_hdr_video_and_its_peak", hdr_brightness_scales_hdr_video_and_its_peak},
		{"hlg_on_hdr_is_shown_for_the_display_peak", hlg_on_hdr_is_shown_for_the_display_peak},
	};
	return test::run_tests(tests);
}
