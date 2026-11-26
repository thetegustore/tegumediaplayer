// Turns a frame's samples into RGB in the output's encoding, one pixel per luma sample

#include "quad.hlsli"

cbuffer convert : register(b1) {
	float4 yuv_row0;   // (Y, Cb, Cr, 1) to R'
	float4 yuv_row1;   // to G'
	float4 yuv_row2;   // to B'
	float4 gamut_row0; // linear source RGB to linear output RGB
	float4 gamut_row1;
	float4 gamut_row2;
	float2 chroma_scale; // chroma texture coordinates from luma ones
	float2 chroma_offset;
	uint transfer;     // 0 already in the output's encoding, 1 SDR gamma, 2 PQ, 3 HLG
	uint output_pq;    // PQ for HDR output, else BT.1886 gamma for SDR
	float sdr_white;   // nits
	float hlg_peak;    // nits of the display the HLG system gamma is for
	float tone_source; // PQ code of the source's peak
	float tone_target; // PQ code of the output's peak
	float brightness;  // factor on the nits of HDR video shown in HDR
	float unused;
};

Texture2D<float4> plane0 : register(t0);
Texture2D<float4> plane1 : register(t1);
Texture2D<float4> plane2 : register(t2);
SamplerState linear_clamp : register(s0);

// SMPTE ST 2084
static const float pq_m1 = 2610.0 / 16384;
static const float pq_m2 = 2523.0 / 4096 * 128;
static const float pq_c1 = 3424.0 / 4096;
static const float pq_c2 = 2413.0 / 4096 * 32;
static const float pq_c3 = 2392.0 / 4096 * 32;

// The bases of pow below are never negative, which abs() tells the compiler
float3 pq_to_nits(float3 e) {
	float3 p = pow(abs(e), 1 / pq_m2);
	return 10000 * pow(abs(max(p - pq_c1, 0) / (pq_c2 - pq_c3 * p)), 1 / pq_m1);
}

float3 nits_to_pq(float3 nits) {
	float3 y = pow(max(nits, 0) / 10000, pq_m1);
	return pow((pq_c1 + pq_c2 * y) / (1 + pq_c3 * y), pq_m2);
}

// BT.2100 HLG: the inverse OETF, then the OOTF for a display of hlg_peak nits
float3 hlg_to_nits(float3 e) {
	const float a = 0.17883277, b = 0.28466892, c = 0.55991073;
	float3 scene = e <= 0.5 ? e * e / 3 : (exp((e - c) / a) + b) / 12;
	float ys = max(dot(scene, float3(0.2627, 0.6780, 0.0593)), 1e-6);
	float gamma = 1.2 + 0.42 * log10(hlg_peak / 1000);
	return hlg_peak * pow(ys, gamma - 1) * scene;
}

// The BT.2390 EETF on the brightest channel, scaling all three so hues stay
float3 tone_map(float3 nits) {
	float m = max(max(nits.r, nits.g), nits.b);
	if (m <= 0)
		return nits;
	float e1 = min(nits_to_pq(m).x / tone_source, 1);
	float max_lum = tone_target / tone_source;
	float ks = 1.5 * max_lum - 0.5;
	float e2 = e1;
	if (e1 > ks) {
		float t = (e1 - ks) / (1 - ks);
		float t2 = t * t, t3 = t2 * t;
		e2 = (2 * t3 - 3 * t2 + 1) * ks + (t3 - 2 * t2 + t) * (1 - ks) + (-2 * t3 + 3 * t2) * max_lum;
	}
	return nits * (pq_to_nits(e2 * tone_source).x / m);
}

float3 to_output(float3 encoded) {
	encoded = saturate(encoded);
	if (transfer == 0)
		return encoded;

	float3 nits;
	if (transfer == 1)
		nits = pow(encoded, 2.4) * sdr_white;
	else if (transfer == 2)
		nits = pq_to_nits(encoded);
	else
		nits = hlg_to_nits(encoded);
	nits *= brightness;
	if (tone_source > tone_target)
		nits = tone_map(nits);
	nits = max(float3(dot(gamut_row0.rgb, nits), dot(gamut_row1.rgb, nits), dot(gamut_row2.rgb, nits)), 0);

	if (output_pq)
		return nits_to_pq(nits);
	return pow(saturate(nits / sdr_white), 1 / 2.4);
}

float3 yuv_to_rgb(float y, float2 c) {
	float4 v = float4(y, c, 1);
	return float3(dot(yuv_row0, v), dot(yuv_row1, v), dot(yuv_row2, v));
}

float2 chroma_uv(float2 uv) {
	return uv * chroma_scale + chroma_offset;
}

// Luma plane and an interleaved CbCr plane, as in NV12 and P010
float4 ps_convert_semiplanar(vs_out i) : SV_Target {
	float2 c = plane1.Sample(linear_clamp, chroma_uv(i.uv)).rg;
	return float4(to_output(yuv_to_rgb(plane0.Sample(linear_clamp, i.uv).r, c)), 1);
}

// Separate Y, Cb and Cr planes
float4 ps_convert_planar(vs_out i) : SV_Target {
	float2 c = float2(plane1.Sample(linear_clamp, chroma_uv(i.uv)).r, plane2.Sample(linear_clamp, chroma_uv(i.uv)).r);
	return float4(to_output(yuv_to_rgb(plane0.Sample(linear_clamp, i.uv).r, c)), 1);
}

float4 ps_convert_rgb(vs_out i) : SV_Target {
	return float4(to_output(plane0.Sample(linear_clamp, i.uv).rgb), 1);
}
