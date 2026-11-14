#include "lights.hlsli"

float4 lib_ps() : SV_Target
{
    return warm(0.25);
}
