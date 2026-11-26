// The position comes last, so the pixel shader's inputs match the first outputs. Colors arrive as
// D3DCOLOR values read as RGBA, so they are swizzled to BGRA.
void VS( float3 vPosIn     : POSITION,
         float4 vDiffuseIn : COLOR,
         float4 uv_in      : TEXCOORD0,  // .xy = UVs to use (unwarped), .zw = IGNORE
         float2 rad_ang_in : TEXCOORD1,  // .x = rad, .y = ang
     out float4 _vDiffuse  : COLOR,
     out float2 _uv        : TEXCOORD0,
     out float2 _rad_ang   : TEXCOORD1,
     out float4 vPosProj   : POSITION )
{
    vPosProj = float4(vPosIn.x, vPosIn.y, vPosIn.z, 1);
    _vDiffuse = vDiffuseIn.zyxw;
    _uv = uv_in.xy;
    _rad_ang = rad_ang_in.xy;
}
