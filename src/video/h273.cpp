#include "video/h273.hpp"

#include <algorithm>
#include <cmath>

namespace tegu::h273 {

namespace {

// White points
constexpr xy d65 = {0.3127, 0.3290};
constexpr xy illuminant_c = {0.310, 0.316};
constexpr xy dci_white = {0.314, 0.351};
constexpr xy illuminant_e = {1.0 / 3, 1.0 / 3};

}

std::optional<primaries_xy> chromaticities(primaries code) {
	switch (code) {
	case primaries::bt709:
		return primaries_xy{{0.640, 0.330}, {0.300, 0.600}, {0.150, 0.060}, d65};
	case primaries::bt470m:
		return primaries_xy{{0.670, 0.330}, {0.210, 0.710}, {0.140, 0.080}, illuminant_c};
	case primaries::bt470bg:
		return primaries_xy{{0.640, 0.330}, {0.290, 0.600}, {0.150, 0.060}, d65};
	case primaries::smpte170m:
	case primaries::smpte240m:
		return primaries_xy{{0.630, 0.340}, {0.310, 0.595}, {0.155, 0.070}, d65};
	case primaries::film:
		return primaries_xy{{0.681, 0.319}, {0.243, 0.692}, {0.145, 0.049}, illuminant_c};
	case primaries::bt2020:
		return primaries_xy{{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}, d65};
	case primaries::smpte428:
		// H.273 names CIE 1931 XYZ, whose Z primary has a y of 0, which the RGB to XYZ matrix divides
		// by. As FFmpeg does, the CIE 1931 RGB primaries stand in for it.
		return primaries_xy{{0.735, 0.265}, {0.274, 0.718}, {0.167, 0.009}, illuminant_e};
	case primaries::smpte431:
		return primaries_xy{{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}, dci_white};
	case primaries::smpte432:
		return primaries_xy{{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}, d65};
	case primaries::ebu3213:
		return primaries_xy{{0.630, 0.340}, {0.295, 0.605}, {0.155, 0.077}, d65};
	default:
		return std::nullopt;
	}
}

bool is_hdr(transfer code) {
	return code == transfer::pq || code == transfer::hlg;
}

double nits_to_pq(double nits) {
	constexpr double m1 = 2610.0 / 16384;
	constexpr double m2 = 2523.0 / 4096 * 128;
	constexpr double c1 = 3424.0 / 4096;
	constexpr double c2 = 2413.0 / 4096 * 32;
	constexpr double c3 = 2392.0 / 4096 * 32;
	double l = std::pow(std::max(nits, 0.0) / 10000, m1);
	return std::pow((c1 + c2 * l) / (1 + c3 * l), m2);
}

void chroma_position(chroma_location location, int& x, int& y) {
	switch (location) {
	case chroma_location::left:
		x = 0, y = 128;
		break;
	case chroma_location::center:
		x = 128, y = 128;
		break;
	case chroma_location::top_left:
		x = 0, y = 0;
		break;
	case chroma_location::top:
		x = 128, y = 0;
		break;
	case chroma_location::bottom_left:
		x = 0, y = 256;
		break;
	case chroma_location::bottom:
		x = 128, y = 256;
		break;
	default:
		x = 128, y = 128;
		break;
	}
}

}
