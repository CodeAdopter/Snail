// Shaders for tests/gpu_targets.snail: two targets at once, the screen blend, and a triangle whose
// slanted edge shows multisampling.

struct Pair
{
    float4 first : SV_Target0;
    float4 second : SV_Target1;
};

Pair pair_ps(float4 position : SV_Position)
{
    Pair o;
    o.first = float4(0.25, 0.5, 0.75, 1.0);
    o.second = float4(1.0, 0.5, 0.0, 0.25);
    return o;
}

float4 half_red_ps(float4 position : SV_Position) : SV_Target0
{
    return float4(0.5, 0.0, 0.0, 0.5);
}

// The lower left half of the screen, cut by a diagonal that crosses pixels part way.
float4 slant_vs(uint id : SV_VertexID) : SV_Position
{
    float2 corners[3] = { float2(-1.0, -1.0), float2(1.0, -1.0), float2(-1.0, 1.0) };
    return float4(corners[id], 0.0, 1.0);
}

float4 white_ps(float4 position : SV_Position) : SV_Target0
{
    return float4(1.0, 1.0, 1.0, 1.0);
}
