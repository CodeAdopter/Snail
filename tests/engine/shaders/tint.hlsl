// The hot reload test draws with this, and with copies of it in other colours.

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float4 tint_ps(FullscreenOut i) : SV_Target0
{
    return float4(1.0, 0.0, 0.0, 1.0);
}
