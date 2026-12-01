// Bloom: the light past a threshold spread wide by a chain of ever smaller images, each half the
// one before, read back up the chain with a soft tent and added in, so a bright thing gets a smooth
// glow with a long tail for a few passes over a fraction of the frame's pixels (render/bloom.snail).

Texture2D<float4> source : register(t0, space2);
SamplerState source_sampler : register(s0, space2);

// x and y are a texel of the image read; z the threshold on the way down from the scene, how much of
// the smaller image goes into the larger on the way up.
cbuffer BloomUniforms : register(b0, space3)
{
    float4 bloom;
};

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float3 bloom_read(float2 uv)
{
    return source.SampleLevel(source_sampler, uv, 0.0).rgb;
}

// The scene at uv, a NaN or an infinity in it read as black. A shader that normalizes a zero vector
// or divides by nothing writes one to a pixel, and each level of the chain mixes in its neighbours,
// so that one pixel would come out of the chain as a black square as wide as the deepest level
// reaches, flickering wherever it lands. The test reads the bits, which no optimizer assumes away.
float3 bloom_scene(float2 uv)
{
    float3 c = bloom_read(uv);
    uint3 e = asuint(c) & 0x7f800000u;
    return any(e == 0x7f800000u) ? float3(0.0, 0.0, 0.0) : c;
}

// What of a colour is past the threshold, kept in its hue: none of a colour whose brightest channel
// is at or under it, more the further over it goes.
float3 bloom_bright(float3 c)
{
    float l = max(c.r, max(c.g, c.b));
    return c * saturate((l - bloom.z) / max(l, 0.0001));
}

// Four reads on the corners between texels round the middle and one on it, each the average of the
// 2x2 texels it falls between, so a 4x4 block of the image goes into a texel half its size, the
// middle weighted most.
float4 bloom_first_ps(FullscreenOut i) : SV_Target0
{
    float2 t = bloom.xy;
    float3 c = bloom_bright(bloom_scene(i.uv)) * 4.0;
    c += bloom_bright(bloom_scene(i.uv + float2(-t.x, -t.y)));
    c += bloom_bright(bloom_scene(i.uv + float2(t.x, -t.y)));
    c += bloom_bright(bloom_scene(i.uv + float2(-t.x, t.y)));
    c += bloom_bright(bloom_scene(i.uv + float2(t.x, t.y)));
    return float4(c * 0.125, 1.0);
}

float4 bloom_down_ps(FullscreenOut i) : SV_Target0
{
    float2 t = bloom.xy;
    float3 c = bloom_read(i.uv) * 4.0;
    c += bloom_read(i.uv + float2(-t.x, -t.y));
    c += bloom_read(i.uv + float2(t.x, -t.y));
    c += bloom_read(i.uv + float2(-t.x, t.y));
    c += bloom_read(i.uv + float2(t.x, t.y));
    return float4(c * 0.125, 1.0);
}

// The smaller image through a 3x3 tent a texel of it wide, scaled by z, added onto the larger one.
float4 bloom_up_ps(FullscreenOut i) : SV_Target0
{
    float2 t = bloom.xy;
    float3 c = bloom_read(i.uv) * 4.0;
    c += (bloom_read(i.uv + float2(-t.x, 0.0)) + bloom_read(i.uv + float2(t.x, 0.0)) + bloom_read(i.uv + float2(0.0, -t.y)) + bloom_read(i.uv + float2(0.0, t.y))) * 2.0;
    c += bloom_read(i.uv + float2(-t.x, -t.y)) + bloom_read(i.uv + float2(t.x, -t.y)) + bloom_read(i.uv + float2(-t.x, t.y)) + bloom_read(i.uv + float2(t.x, t.y));
    return float4(c * (bloom.z / 16.0), 1.0);
}
