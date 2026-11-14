// Uses uniform buffers 0 and 2 but not 1, which DXC drops, so SDL must still be told of three.
cbuffer First : register(b0, space3)
{
    float4 first;
};

cbuffer Unused : register(b1, space3)
{
    float4 unused;
};

cbuffer Third : register(b2, space3)
{
    float4 third;
};

float4 gap_ps() : SV_Target0
{
    return first + third;
}
