// Includes a file from outside its own folder, which snailc's cache must notice changing.
#include "../shared/shade.hlsli"

float4 far_ps() : SV_Target0
{
    return float4(shade_level(), 0.0, 0.0, 1.0);
}
