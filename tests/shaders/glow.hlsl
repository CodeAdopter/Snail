#include "shared.hlsli"

cbuffer GlowValues : register(b0, space3) { Glow glow; };

float4 glow_ps() : SV_Target0
{
    return glow.color * glow.strength + glow.spots[Spots - 1] * glow.size.x;
}
