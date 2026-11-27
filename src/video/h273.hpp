#pragma once

#include <cstdint>
#include <optional>

namespace tegu::h273 {

// The code points of ITU-T H.273 that the player reads. A frame may carry other values, which the
// player treats as unspecified.

enum class primaries : uint8_t {
	bt709 = 1,
	unspecified = 2,
	bt470m = 4,
	bt470bg = 5,
	smpte170m = 6,
	smpte240m = 7,
	film = 8,
	bt2020 = 9,
	smpte428 = 10,
	smpte431 = 11,
	smpte432 = 12,
	ebu3213 = 22,
};

enum class transfer : uint8_t {
	bt709 = 1,
	unspecified = 2,
	smpte170m = 6,
	srgb = 13,
	pq = 16,  // SMPTE ST 2084
	hlg = 18, // ARIB STD-B67
};

enum class matrix : uint8_t {
	rgb = 0,
	bt709 = 1,
	unspecified = 2,
	fcc = 4,
	bt470bg = 5,
	smpte170m = 6,
	smpte240m = 7,
	bt2020_ncl = 9,
	bt2020_cl = 10,
};

// Where chroma samples sit, as H.273's chroma_sample_loc_type plus 1, with 0 for unspecified, as the
// plugin API gives it
enum class chroma_location : uint8_t {
	unspecified = 0,
	left = 1,
	center = 2,
	top_left = 3,
	top = 4,
	bottom_left = 5,
	bottom = 6,
};

// CIE 1931 chromaticity
struct xy {
	double x = 0;
	double y = 0;
};

struct primaries_xy {
	xy red;
	xy green;
	xy blue;
	xy white;
};

// The chromaticities of the primaries and the white point, or nothing for a code point that has none
std::optional<primaries_xy> chromaticities(primaries code);

// Whether the transfer function is one of HDR video's
bool is_hdr(transfer code);

// The PQ code value, from 0 to 1, of the luminance in nits, by SMPTE ST 2084
double nits_to_pq(double nits);

// The first chroma sample's position from the first luma sample, in 1/256 of a luma sample. A value
// that names no location, unspecified among them, gives the center.
void chroma_position(chroma_location location, int& x, int& y);

}
