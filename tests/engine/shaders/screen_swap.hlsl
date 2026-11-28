// A screen post that swaps red and blue on the right half of the finished frame and dims it by the
// block's amount, to test that it sees the UI with the scene and that its block reaches it.

Texture2D<float4> frame_in : register(t0, space2);
SamplerState frame_sampler : register(s0, space2);

cbuffer PostUniforms : register(b0, space3)
{
    float4 settings;
};

cbuffer ScreenBlock : register(b1, space3)
{
    float4 amount;
};

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float4 swap_ps(FullscreenOut i) : SV_Target0
{
    float3 c = frame_in.Sample(frame_sampler, i.uv).rgb;
    if (i.uv.x > 0.5)
        c = c.bgr * amount.x;
    return float4(c, 1.0);
}
