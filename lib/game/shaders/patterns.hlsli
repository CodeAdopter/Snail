// The patterns a sculpted part's look lays on its surface (lib/sculpt/look.snail), and the integer
// hash they and a scatter's cells are drawn from. lib/sculpt/pattern.snail and lib/sculpt/scatter.snail
// compute the same on the CPU, so a sheet, the field view and a game's meshes agree. Included by
// field_view.hlsl and sculpted.hlsl.

#ifndef SNAIL_PATTERNS_HLSLI
#define SNAIL_PATTERNS_HLSLI

// Wellons's lowbias32: `x` well mixed.
uint mix_bits(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    x ^= x >> 16;
    return x;
}

// A number from 0 up to but not including 1 from `h`'s high 24 bits.
float unit_of(uint h)
{
    return (float)(h >> 8) * (1.0 / 16777216.0);
}

// The hash of the cell at whole coordinates `c`. lib/sculpt/pattern.snail computes the same, so a
// sheet shows a pattern's spots and speckles where the workshop does.
uint hash_bits(float3 c)
{
    int3 i = (int3)c;
    uint h = mix_bits(0x9e3779b9u * (uint)i.x + 1u);
    h = mix_bits(h + 0x85ebca6bu * (uint)i.y);
    return mix_bits(h + 0xc2b2ae35u * (uint)i.z);
}

// Three numbers from 0 up to but not including 1 for the cell at `c`.
float3 hash3(float3 c)
{
    uint h = hash_bits(c);
    return float3(unit_of(mix_bits(h + 1u)), unit_of(mix_bits(h + 2u)), unit_of(mix_bits(h + 3u)));
}

// The first of hash3's numbers alone.
float hash1(float3 c)
{
    return unit_of(mix_bits(hash_bits(c) + 1u));
}

float value_noise(float3 x)
{
    float3 i = floor(x);
    float3 f = frac(x);
    float3 u = f * f * (3.0 - 2.0 * f);
    float n000 = hash1(i);
    float n100 = hash1(i + float3(1, 0, 0));
    float n010 = hash1(i + float3(0, 1, 0));
    float n110 = hash1(i + float3(1, 1, 0));
    float n001 = hash1(i + float3(0, 0, 1));
    float n101 = hash1(i + float3(1, 0, 1));
    float n011 = hash1(i + float3(0, 1, 1));
    float n111 = hash1(i + float3(1, 1, 1));
    return lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
        lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
}

// How much of a part's pattern color shows at `at`: 0 to 1. Kinds: 1 stripes, 2 spots, 3 checks,
// 4 speckles (sculpt/look's Pattern).
float pattern_amount(uint kind, float3 at, float size)
{
    float3 x = at / size;
    if (kind == 1)
    {
        float band = abs(frac(x.y * 0.5) - 0.5) * 2.0;
        return smoothstep(0.46, 0.54, band);
    }
    if (kind == 2)
    {
        float3 cell = floor(x);
        float nearest = 10.0;
        [loop] for (int k = 0; k < 27; k++)
        {
            float3 at_cell = cell + float3(k % 3 - 1, (k / 3) % 3 - 1, k / 9 - 1);
            float3 middle = at_cell + 0.15 + hash3(at_cell) * 0.7;
            nearest = min(nearest, length(x - middle));
        }
        return 1.0 - smoothstep(0.3, 0.36, nearest);
    }
    if (kind == 3)
    {
        float3 cell = floor(x);
        return fmod(abs(cell.x + cell.y + cell.z), 2.0);
    }
    if (kind == 4)
    {
        float n = value_noise(x * 2.0) * 0.55 + value_noise(x * 4.1) * 0.3 + value_noise(x * 8.3) * 0.15;
        return saturate((n - 0.35) * 1.6);
    }
    return 0.0;
}

#endif
