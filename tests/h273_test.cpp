// The H.273 code points' primaries, chroma locations and PQ curve, against FFmpeg's

#include "video/h273.hpp"

#include "ffmpeg/ffmpeg.hpp"
#include "support/check.hpp"
#include "support/run.hpp"
#include "support/within.hpp"

using namespace tegu;

namespace {

bool matches(const h273::xy& ours, const AVCIExy& theirs) {
	return test::within(ours.x, av_q2d(theirs.x), 1e-6) && test::within(ours.y, av_q2d(theirs.y), 1e-6);
}

void each_code_point_has_ffmpegs_primaries() {
	for (int code = 0; code < 256; code++) {
		std::optional<h273::primaries_xy> ours = h273::chromaticities(h273::primaries(code));
		const AVColorPrimariesDesc* theirs = av_csp_primaries_desc_from_id(AVColorPrimaries(code));
		CHECK(ours.has_value() == (theirs != nullptr));
		if (!ours || !theirs)
			continue;
		CHECK(matches(ours->red, theirs->prim.r));
		CHECK(matches(ours->green, theirs->prim.g));
		CHECK(matches(ours->blue, theirs->prim.b));
		CHECK(matches(ours->white, theirs->wp));
	}
}

void each_chroma_location_sits_where_ffmpeg_puts_it() {
	for (int code = 0; code <= 7; code++) {
		int x = 0, y = 0;
		h273::chroma_position(h273::chroma_location(code), x, y);
		int fx = 128, fy = 128;
		if (av_chroma_location_enum_to_pos(&fx, &fy, AVChromaLocation(code)) < 0)
			fx = fy = 128;
		CHECK(x == fx && y == fy);
	}
}

void pq_follows_ffmpegs_curve() {
	av_csp_trc_function pq = av_csp_trc_func_from_id(AVCOL_TRC_SMPTE2084);
	for (double nits : {0.0, 0.01, 1.0, 100.0, 203.0, 1000.0, 4000.0, 10000.0})
		CHECK(test::within(h273::nits_to_pq(nits), pq(nits), 1e-9));
}

}

int main() {
	const test::test_case tests[] = {
		{"each_code_point_has_ffmpegs_primaries", each_code_point_has_ffmpegs_primaries},
		{"each_chroma_location_sits_where_ffmpeg_puts_it", each_chroma_location_sits_where_ffmpeg_puts_it},
		{"pq_follows_ffmpegs_curve", pq_follows_ffmpegs_curve},
	};
	return test::run_tests(tests);
}
