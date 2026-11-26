// Direct3D 9's fixed-function pipeline as MilkDrop's 2D drawing uses it. Positions come in MilkDrop's
// 2D space, where y grows downward, and the vertex color is multiplied by the texture of stage 0 when
// one is bound. Colors come in as D3DCOLOR values read as RGBA, so they are swizzled to BGRA.

Texture2D stage0 : register(t0);
SamplerState stage0_sampler : register(s0);

// The position comes last, so pixel shaders that read only the first outputs still match
struct vertex_output {
	float4 color : COLOR;
	float2 uv : TEXCOORD0;
	float4 position : SV_Position;
};

vertex_output vs_color(float3 position : POSITION, float4 color : COLOR) {
	vertex_output o;
	o.color = color.zyxw;
	o.uv = float2(0, 0);
	o.position = float4(position.x, -position.y, position.z, 1);
	return o;
}

vertex_output vs_textured(float3 position : POSITION, float4 color : COLOR, float2 uv : TEXCOORD0) {
	vertex_output o;
	o.color = color.zyxw;
	o.uv = uv;
	o.position = float4(position.x, -position.y, position.z, 1);
	return o;
}

float4 ps_color(float4 color : COLOR) : SV_Target {
	return color;
}

float4 ps_textured(float4 color : COLOR, float2 uv : TEXCOORD0) : SV_Target {
	return color * stage0.Sample(stage0_sampler, uv);
}
