// The bloom test's finish: green where the scene holds a NaN or an infinity, else magenta where the
// bloom does, else the scene with its bloom.

Texture2D<float4> scene : register(t0, space2);
SamplerState scene_sampler : register(s0, space2);
Texture2D<float4> bloom : register(t1, space2);
SamplerState bloom_sampler : register(s1, space2);

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// Read by the bits, which no optimizer assumes away.
bool broken(float3 v)
{
    uint3 e = asuint(v) & 0x7f800000u;
    return any(e == 0x7f800000u);
}

float4 check_ps(FullscreenOut i) : SV_Target0
{
    float3 c = scene.SampleLevel(scene_sampler, i.uv, 0.0).rgb;
    if (broken(c)) return float4(0.0, 1.0, 0.0, 1.0);
    float3 glow = bloom.SampleLevel(bloom_sampler, i.uv, 0.0).rgb;
    if (broken(glow)) return float4(1.0, 0.0, 1.0, 1.0);
    return float4(saturate(c + glow), 1.0);
}
