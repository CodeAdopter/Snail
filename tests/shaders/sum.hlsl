StructuredBuffer<float> values : register(t0, space0);
RWStructuredBuffer<float> sums : register(u0, space1);
cbuffer Count : register(b0, space2) { uint count; };

[numthreads(64, 1, 1)]
void cs_main(uint3 id : SV_DispatchThreadID)
{
    if (id.x < count) sums[id.x] = values[id.x] * 2.0;
}
