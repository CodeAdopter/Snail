// Full-screen passes over the scene, ending in the tone map that brings the half-float scene to the
// screen's sRGB.

Texture2D<float4> scene : register(t0, space2);
SamplerState scene_sampler : register(s0, space2);

cbuffer PostUniforms : register(b0, space3)
{
    float4 settings;
};

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// Returns a corner of one triangle large enough to cover the screen, made from the vertex number
// alone.
FullscreenOut fullscreen_vs(uint id : SV_VertexID)
{
    FullscreenOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}

// Returns `x` through Narkowicz's fit of the ACES film curve, whose highlights roll off softly and
// never clip hard.
float3 aces(float3 x)
{
    return saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
}

// Returns the linear color `c` encoded as sRGB.
float3 linear_to_srgb(float3 c)
{
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

// Draws the scene tone mapped with ACES and encoded as sRGB. `settings.x` is the exposure.
float4 tonemap_ps(FullscreenOut i) : SV_Target0
{
    float3 c = scene.Sample(scene_sampler, i.uv).rgb * settings.x;
    return float4(linear_to_srgb(aces(c)), 1.0);
}

Texture2D<float4> bloom_light : register(t1, space2);
SamplerState bloom_sampler : register(s1, space2);

// `x` is how many times over the bloom is added to the scene.
cbuffer BloomAdd : register(b1, space3)
{
    float4 bloom_add;
};

// Draws the scene with its bloom added (render/bloom), tone mapped with ACES and encoded as sRGB, as
// `tonemap_ps` does.
float4 tonemap_bloom_ps(FullscreenOut i) : SV_Target0
{
    float3 light = scene.Sample(scene_sampler, i.uv).rgb + bloom_light.Sample(bloom_sampler, i.uv).rgb * bloom_add.x;
    return float4(linear_to_srgb(aces(light * settings.x)), 1.0);
}

// Draws the color in `settings`, the scene's sky, wherever it covers, at the far depth its triangle
// lies at. This wipes part of a scene back to what a whole frame's clear leaves there.
float4 wipe_ps(FullscreenOut i) : SV_Target0
{
    return settings;
}

// Writes nothing but the far depth its triangle lies at, to wipe part of a shadow map.
void wipe_depth_ps(FullscreenOut i)
{
}

// Draws the scene as it was lit, clamped, for colors given as they are written. This is how
// three.js r128 puts its picture on screen, with no tone mapping and linear output.
float4 plain_ps(FullscreenOut i) : SV_Target0
{
    return float4(saturate(scene.Sample(scene_sampler, i.uv).rgb), 1.0);
}

// Draws the scene as it was lit, clamped, with its alpha kept, for a photo laid over a page.
float4 photo_ps(FullscreenOut i) : SV_Target0
{
    float4 c = scene.Sample(scene_sampler, i.uv);
    return float4(saturate(c.rgb), saturate(c.a));
}

// Draws the scene darkened toward the corners. `settings.y` is how strongly.
float4 vignette_ps(FullscreenOut i) : SV_Target0
{
    float3 c = scene.Sample(scene_sampler, i.uv).rgb;
    float2 d = i.uv - 0.5;
    return float4(c * (1.0 - settings.y * dot(d, d) * 2.0), 1.0);
}
