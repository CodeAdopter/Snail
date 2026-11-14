Texture2D<float4> tex : register(t0, space2);
SamplerState smp : register(s0, space2);
cbuffer Tint : register(b0, space3) { float4 tint; };

float4 ps_main(float2 uv : TEXCOORD0) : SV_Target0
{
    return tex.Sample(smp, uv) * tint;
}
