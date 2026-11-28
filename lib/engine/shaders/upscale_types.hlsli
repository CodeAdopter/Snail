// Written by snailc from what upscale_block.snail marks @hlsl. Change it there, not here.
#ifndef SNAIL_UPSCALE_TYPES_HLSLI
#define SNAIL_UPSCALE_TYPES_HLSLI

#define WarpMovers 16

struct UpscaleBlock
{
    float4 con;
    float4 sharp;
};

struct WarpBlock
{
    float4x4 inv;
    float4x4 cur;
    float4 c[16];
    float4 b[16];
    float4 d[16];
    float4 n;
};

#endif
