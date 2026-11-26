#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "math/matrix3.hpp"
#include "video/video_options.hpp"

#include <array>
#include <cstdint>

namespace tegu {

// The colors a frame's R'G'B' values are encoded in
struct color_description {
	AVColorTransferCharacteristic transfer = AVCOL_TRC_UNSPECIFIED;
	AVColorPrimaries primaries = AVCOL_PRI_UNSPECIFIED;
	double peak = 0; // nits of the brightest pixel the stream declares, 0 when it declares none

	bool operator==(const color_description&) const = default;
};

// The frame's tags, with the peak from its content light level or else its mastering display
color_description describe_color(const AVFrame* frame);

bool is_hdr(AVColorTransferCharacteristic transfer);

// What converted frames are encoded for
struct display_output {
	bool hdr = false; // PQ with BT.2020 primaries, else BT.1886 gamma with BT.709 primaries
	double peak = 0;  // nits the display shows at most in HDR
	double sdr_white = default_sdr_white_nits; // nits that SDR white stands for
	double hdr_brightness = 1; // factor on the nits of HDR video in HDR output

	bool operator==(const display_output&) const = default;
};

// How the convert shaders turn R'G'B' into the output's encoding
struct color_conversion {
	enum transfer_kind : uint32_t {
		as_is,      // the output's own encoding already
		gamma,      // SDR through linear light, for other primaries
		pq,         // SMPTE ST 2084
		hlg,        // ARIB STD-B67
	};

	transfer_kind transfer = as_is;
	std::array<float, 9> gamut = {1, 0, 0, 0, 1, 0, 0, 0, 1}; // linear source RGB to linear output RGB
	float hlg_peak = 0; // nits of the display the HLG system gamma is for
	float tone_source = 0; // PQ code of the source's peak. Brighter than the target, it gets tone mapped.
	float tone_target = 0; // PQ code of the output's peak
	float brightness = 1; // factor on the source's nits, before tone mapping
};

// SDR sources without primaries count as BT.709, and HDR ones as BT.2020. HDR sources without a
// peak count as 1000 nits.
color_conversion plan_conversion(const color_description& source, const display_output& output);

// Row-major matrix from linear RGB in one set of primaries to another, with the white point
// adapted by the Bradford transform. Unknown primaries give the identity.
mat3 gamut_matrix(AVColorPrimaries from, AVColorPrimaries to);

}
