// Scales a converted frame or the picture to the viewport

#include "quad.hlsli"

cbuffer scale : register(b1) {
	uint filter; // scale_params::filter_kind in shader_params.hpp
	float3 unused;
};

static const uint filter_catmull_rom = 1;
static const uint filter_bilinear = 2;
static const uint filter_nearest = 3;

Texture2D<float4> image : register(t0);
SamplerState trilinear : register(s0);

// Catmull-Rom from nine bilinear reads, each of which blends a pair of the sixteen texels the
// filter covers
float3 catmull_rom(float2 uv) {
	float2 size;
	image.GetDimensions(size.x, size.y);
	float2 pos = uv * size;
	float2 center = floor(pos - 0.5) + 0.5;
	float2 f = pos - center;

	float2 w0 = f * (-0.5 + f * (1 - 0.5 * f));
	float2 w1 = 1 + f * f * (-2.5 + 1.5 * f);
	float2 w2 = f * (0.5 + f * (2 - 1.5 * f));
	float2 w3 = f * f * (-0.5 + 0.5 * f);
	float2 w12 = w1 + w2;
	float2 p0 = (center - 1) / size;
	float2 p12 = (center + w2 / w12) / size;
	float2 p3 = (center + 2) / size;

	float3 sum = 0;
	sum += image.SampleLevel(trilinear, float2(p0.x, p0.y), 0).rgb * w0.x * w0.y;
	sum += image.SampleLevel(trilinear, float2(p12.x, p0.y), 0).rgb * w12.x * w0.y;
	sum += image.SampleLevel(trilinear, float2(p3.x, p0.y), 0).rgb * w3.x * w0.y;
	sum += image.SampleLevel(trilinear, float2(p0.x, p12.y), 0).rgb * w0.x * w12.y;
	sum += image.SampleLevel(trilinear, float2(p12.x, p12.y), 0).rgb * w12.x * w12.y;
	sum += image.SampleLevel(trilinear, float2(p3.x, p12.y), 0).rgb * w3.x * w12.y;
	sum += image.SampleLevel(trilinear, float2(p0.x, p3.y), 0).rgb * w0.x * w3.y;
	sum += image.SampleLevel(trilinear, float2(p12.x, p3.y), 0).rgb * w12.x * w3.y;
	sum += image.SampleLevel(trilinear, float2(p3.x, p3.y), 0).rgb * w3.x * w3.y;
	return sum;
}

// The texel the point falls in, read at its center so the linear sampler doesn't blend
float3 nearest_texel(float2 uv) {
	float2 size;
	image.GetDimensions(size.x, size.y);
	return image.SampleLevel(trilinear, (floor(uv * size) + 0.5) / size, 0).rgb;
}

float4 ps_scale(vs_out i) : SV_Target {
	float3 rgb;
	if (filter == filter_catmull_rom)
		rgb = catmull_rom(i.uv);
	else if (filter == filter_bilinear)
		rgb = image.SampleLevel(trilinear, i.uv, 0).rgb;
	else if (filter == filter_nearest)
		rgb = nearest_texel(i.uv);
	else
		rgb = image.Sample(trilinear, i.uv).rgb;
	return float4(saturate(rgb), 1);
}

// The picture is premultiplied, so it needs no blending over black
float4 ps_picture(vs_out i) : SV_Target {
	return float4(image.Sample(trilinear, i.uv).rgb, 1);
}
