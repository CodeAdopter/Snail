// Declares texture slot 1 before slot 0, so DXC lists slot 1 first. SDL is told of two samplers.
Texture2D<float4> second : register(t1, space2);
SamplerState second_sampler : register(s1, space2);
Texture2D<float4> first : register(t0, space2);
SamplerState first_sampler : register(s0, space2);

float4 pair_ps(float4 at : SV_Position) : SV_Target0
{
    return second.SampleLevel(second_sampler, at.xy, 0.0) + first.SampleLevel(first_sampler, at.xy, 0.0);
}
