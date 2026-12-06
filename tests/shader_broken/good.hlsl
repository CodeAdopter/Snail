// Two fragment shaders that compile, beside broken.hlsl, which does not.

float4 good_ps() : SV_Target0
{
    return float4(1.0, 0.5, 0.25, 1.0);
}

float4 other_ps() : SV_Target0
{
    return float4(0.25, 0.5, 1.0, 1.0);
}
