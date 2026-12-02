// Bloom: the light past a threshold, spread wide by a chain of ever smaller images, each half the
// size of the one before. The chain is read back up with a soft tent filter and added in, so a
// bright thing gets a smooth glow with a long tail, for a few passes over a fraction of the frame's
// pixels (render/bloom.snail).

Texture2D<float4> source : register(t0, space2);
SamplerState source_sampler : register(s0, space2);

// `x` and `y` are the size of a texel of the image read. On the way down from the scene, `z` is the
// threshold. On the way up, it is how much of the smaller image goes into the larger one.
cbuffer BloomUniforms : register(b0, space3)
{
    float4 bloom;
};

struct FullscreenOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// Returns the color of the image read at `uv`, from mip level 0.
float3 bloom_read(float2 uv)
{
    return source.SampleLevel(source_sampler, uv, 0.0).rgb;
}

// Returns the scene's color at `uv`, with a NaN or an infinity in it read as black. A shader that
// normalizes a zero vector or divides by zero writes one to a pixel. Each level of the chain mixes
// in its neighbors, so that one pixel would come out of the chain as a black square as wide as the
// deepest level reaches, flickering wherever it lands. The test reads the exponent bits, which no
// optimizer assumes away.
float3 bloom_scene(float2 uv)
{
    float3 c = bloom_read(uv);
    uint3 e = asuint(c) & 0x7f800000u;
    return any(e == 0x7f800000u) ? float3(0.0, 0.0, 0.0) : c;
}

// Returns the part of color `c` that is past the threshold, keeping its hue. A color whose
// brightest channel is at or under the threshold gives none, and more the further over it goes.
float3 bloom_bright(float3 c)
{
    float l = max(c.r, max(c.g, c.b));
    return c * saturate((l - bloom.z) / max(l, 0.0001));
}

// Draws the first, half-size level from the scene's bright parts. It makes four reads on the
// corners between texels around the middle and one on it, each the average of the 2x2 texels it
// falls between. So a 4x4 block of the image goes into one texel of half the size, with the middle
// weighted most.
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

// Draws the next smaller level from the one before, with the same five reads as `bloom_first_ps`.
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

// Draws the smaller image onto the larger one through a 3x3 tent filter one texel of it wide,
// scaled by `z`. The middle weighs 4, the sides 2 and the corners 1, out of 16.
float4 bloom_up_ps(FullscreenOut i) : SV_Target0
{
    float2 t = bloom.xy;
    float3 c = bloom_read(i.uv) * 4.0;
    c += (bloom_read(i.uv + float2(-t.x, 0.0)) + bloom_read(i.uv + float2(t.x, 0.0)) + bloom_read(i.uv + float2(0.0, -t.y)) + bloom_read(i.uv + float2(0.0, t.y))) * 2.0;
    c += bloom_read(i.uv + float2(-t.x, -t.y)) + bloom_read(i.uv + float2(t.x, -t.y)) + bloom_read(i.uv + float2(-t.x, t.y)) + bloom_read(i.uv + float2(t.x, t.y));
    return float4(c * (bloom.z / 16.0), 1.0);
}
