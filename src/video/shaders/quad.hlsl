// Covers the viewport with a texture

#include "quad.hlsli"

cbuffer quad : register(b0) {
	float2 uv_scale; // the part of the texture the image covers
	float rotation;  // clockwise quarter turns
	float unused;
};

// A four-vertex triangle strip covering the viewport
vs_out vs_main(uint id : SV_VertexID) {
	float2 corner = float2(id & 1, id >> 1);

	// The texel each screen corner shows after rotating the image clockwise
	float2 uv = corner;
	uint turns = uint(rotation);
	if (turns == 1)
		uv = float2(corner.y, 1 - corner.x);
	else if (turns == 2)
		uv = 1 - corner;
	else if (turns == 3)
		uv = float2(1 - corner.y, corner.x);

	vs_out o;
	o.pos = float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1);
	o.uv = uv * uv_scale;
	return o;
}
