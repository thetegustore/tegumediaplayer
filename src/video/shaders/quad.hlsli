// What the quad vertex shader hands every pixel shader

struct vs_out {
	float4 pos : SV_Position;
	float2 uv : TEXCOORD0;
};
