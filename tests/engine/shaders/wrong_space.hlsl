// A fragment shader reading a block where SDL binds the vertex stage's, which no pipeline can bind,
// for hot_reload.snail to see refused.

cbuffer Frame : register(b0, space1)
{
    float4 eye;
};

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float4 tint_ps(FullscreenOut i) : SV_Target0
{
    return eye;
}
