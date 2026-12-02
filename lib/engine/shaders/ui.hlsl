// The overlay: shapes and text in pixels from the top left, drawn over the finished frame.

cbuffer Screen : register(b0, space1)
{
    float4 screen;
};

Texture2D<float4> atlas : register(t0, space2);
SamplerState atlas_sampler : register(s0, space2);

struct UiIn
{
    float2 position : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : TEXCOORD2;
};

struct UiOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : TEXCOORD1;
};

// Places an overlay vertex given in pixels from the top left. `screen.xy` is 2 over the width and
// height in pixels.
UiOut ui_vs(UiIn i)
{
    UiOut o;
    o.position = float4(i.position.x * screen.x - 1.0, 1.0 - i.position.y * screen.y, 0.0, 1.0);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}

// Returns the vertex's color with its alpha times the atlas's coverage at `uv`.
float4 ui_ps(UiOut i) : SV_Target0
{
    return float4(i.color.rgb, i.color.a * atlas.Sample(atlas_sampler, i.uv).a);
}
