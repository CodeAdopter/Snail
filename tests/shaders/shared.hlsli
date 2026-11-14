// Written by snailc from what main.snail marks @hlsl. Change it there, not here.
#ifndef SNAIL_SHARED_HLSLI
#define SNAIL_SHARED_HLSLI

#define Spots 3

struct Glow
{
    float4 color;
    float strength;
    float spread;
    float2 size;
    float4 spots[3];
};

#endif
