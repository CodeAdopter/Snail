#include "palette/lights.hlsli"

cbuffer Lit : register(b0, space3)
{
    float lit_t;
};

float4 lit_ps() : SV_Target
{
    return warm(lit_t);
}
