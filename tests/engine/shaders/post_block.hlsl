// A post pass with a block of its own: the scene's colours times the block's tint, its top half
// swapped for the block's band colour, to test that the block reaches the pass.

Texture2D<float4> scene : register(t0, space2);
SamplerState scene_sampler : register(s0, space2);

cbuffer PostUniforms : register(b0, space3)
{
    float4 settings;
};

cbuffer PostBlock : register(b1, space3)
{
    float4 tint;
    float4 band;
};

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float4 block_ps(FullscreenOut i) : SV_Target0
{
    float3 c = scene.Sample(scene_sampler, i.uv).rgb * tint.rgb;
    if (i.uv.y < band.w)
        c = band.rgb;
    return float4(c, 1.0);
}
