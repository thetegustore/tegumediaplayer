#pragma once

// The shaders' constant buffers, laid out as HLSL packs them

#include <cstdint>

namespace tegu {

// The quad cbuffer in quad.hlsl
struct quad_params {
	float uv_scale[2];
	float rotation;
	float unused;
};
static_assert(sizeof(quad_params) == 16);

// The convert cbuffer in convert.hlsl
struct convert_params {
	float yuv_rows[12];
	float gamut_rows[12];
	float chroma_scale[2];
	float chroma_offset[2];
	uint32_t transfer;
	uint32_t output_pq;
	float sdr_white;
	float hlg_peak;
	float tone_source;
	float tone_target;
	float brightness;
	float unused;
};
static_assert(sizeof(convert_params) == 144);

// The scale cbuffer in scale.hlsl
struct scale_params {
	enum filter_kind : uint32_t {
		shrink,      // trilinear through the mipmaps
		catmull_rom,
		bilinear,
		nearest,
	};

	filter_kind filter;
	float unused[3];
};
static_assert(sizeof(scale_params) == 16);

}
