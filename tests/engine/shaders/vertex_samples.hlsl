// A vertex shader that samples an image, beside fragment shaders that read no uniform block, one
// reading nothing at all and one only an image, for vertex_samples.snail.

Texture2D<float4> lift_map : register(t0, space0);
SamplerState lift_sampler : register(s0, space0);

struct LiftIn
{
    float2 position : TEXCOORD0;
};

struct LiftOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// The square moved right by the red of the image's one texel, half the screen for each 1.
LiftOut lift_vs(LiftIn i)
{
    LiftOut o;
    float shift = lift_map.SampleLevel(lift_sampler, float2(0.5, 0.5), 0.0).r;
    o.position = float4(i.position.x + shift, i.position.y, 0.5, 1.0);
    o.uv = i.position * 0.5 + 0.5;
    return o;
}

float4 bare_ps(LiftOut i) : SV_Target0
{
    return float4(1.0, 1.0, 1.0, 1.0);
}

Texture2D<float4> paint_map : register(t0, space2);
SamplerState paint_sampler : register(s0, space2);

float4 painted_ps(LiftOut i) : SV_Target0
{
    return paint_map.Sample(paint_sampler, i.uv);
}
