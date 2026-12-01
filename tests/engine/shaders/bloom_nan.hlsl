// The bloom test's materials, both over three_vs: one that writes NaN wherever it shows, as a shader
// normalizing a zero vector does, and one showing the normal three_instance_normal hands on.

#include "engine/shaders/three.hlsli"

float4 nan_ps(ThreeOut i) : SV_Target0
{
    float nan = asfloat(0x7fc00000u);
    return float4(nan, nan, nan, 1.0);
}

// The normal as a colour, NaN when the instance's matrix gave it none.
float4 normal_ps(ThreeOut i) : SV_Target0
{
    float3 n = normalize(i.normal);
    return float4(n * 0.5 + 0.5, 1.0);
}
