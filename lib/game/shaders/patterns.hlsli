// The patterns a sculpted part's look lays on its surface (lib/sculpt/look.snail), and the integer
// hash they and a scatter's cells are drawn from, and how a bumped look tilts the normal.
// lib/sculpt/pattern.snail and lib/sculpt/scatter.snail compute the patterns on the CPU, so a sheet
// and a game's meshes agree. Included by sculpted.hlsl, and by any shader of its own that draws
// sculpted looks.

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

// `p` turned by the rotation each octave of speckles samples through, so their cells' grid does
// not show (lib/sculpt/pattern.snail's octave_turn).
float3 octave_turn(float3 p)
{
    return float3(0.8 * p.y + 0.6 * p.z, -0.8 * p.x + 0.36 * p.y - 0.48 * p.z, -0.6 * p.x - 0.48 * p.y + 0.64 * p.z);
}

// How much of a stripe's color shows at `y`, in widths.
float band_of(float y)
{
    float band = abs(frac(y * 0.5) - 0.5) * 2.0;
    return smoothstep(0.46, 0.54, band);
}

// How much of a part's pattern color shows at `at`: 0 to 1. Kinds: 1 stripes, 2 spots, 3 checks,
// 4 speckles, 5 staves, 6 rings, 7 waves, 8 grain, 9 bricks, 10 cells (sculpt/look's Pattern); `spread` is
// how far waves roll and grain wanders, and a brick's length; `lines` is the share of stripes that
// is band, and the width of bricks' mortar.
float pattern_amount(uint kind, float3 at, float size, float spread, float lines)
{
    float3 x = at / size;
    if (kind == 1)
    {
        float band = abs(frac(x.y * 0.5) - 0.5) * 2.0;
        float edge = 1.0 - lines;
        return smoothstep(edge - 0.04, edge + 0.04, band);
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
        float n = value_noise(x * 2.0) * 0.55 + value_noise(octave_turn(x * 4.1)) * 0.3 +
            value_noise(octave_turn(octave_turn(x * 8.3))) * 0.15;
        return saturate((n - 0.35) * 1.6);
    }
    if (kind == 5)
    {
        float u = atan2(at.z, at.x) * (0.15915494 * size);
        float seam = abs(frac(u + 0.5) - 0.5);
        return 1.0 - smoothstep(0.03, 0.07, seam);
    }
    if (kind == 6)
        return band_of(sqrt(x.x * x.x + x.z * x.z));
    if (kind == 7)
        return band_of(x.y + spread / size * sin(x.x * 1.5707963));
    if (kind == 8)
    {
        float wander = (value_noise(float3(x.x * 0.15, x.y * 0.6, x.z * 0.15)) - 0.5) * 2.0 * spread / size;
        float band = abs(frac((x.y + wander) * 0.5) - 0.5) * 2.0;
        return smoothstep(0.35, 0.65, band) * 0.85;
    }
    if (kind == 9)
    {
        float brick = spread > 0.0 ? spread : size * 2.0;
        float course = floor(at.y / size);
        float shift = abs(frac(course * 0.5)) * 2.0 * 0.5;
        float u = frac((at.x + at.z) / brick + shift) * brick;
        float v = (at.y / size - course) * size;
        float gap = min(min(u, brick - u), min(v, size - v));
        float soft = size * 0.02;
        return 1.0 - smoothstep(lines * 0.5 - soft, lines * 0.5 + soft, gap);
    }
    if (kind == 10)
    {
        // The distance to the nearest of a point in each cell, squared: round hollows, creased ridges.
        float3 cell = floor(x);
        float nearest = 10.0;
        [loop] for (int k = 0; k < 27; k++)
        {
            float3 at_cell = cell + float3(k % 3 - 1, (k / 3) % 3 - 1, k / 9 - 1);
            nearest = min(nearest, length(x - (at_cell + hash3(at_cell))));
        }
        return min(nearest * nearest * 2.0, 1.0);
    }
    return 0.0;
}

// Returns the normal `n` of the surface at `world` tilted as if the surface stood out by `height`
// there, in the lengths of the part's space, whose point is `at`: Mikkelsen's surface gradient, from
// how height and place change between neighbouring pixels. The part's lengths are turned into the
// world's after the change is taken, so a part scaled up after it was named bumps deeper. A shader
// of its own that draws sculpted looks bumps as sculpted.hlsl does: when the pattern block's
// pattern_color.w is not 0, n = bumped_normal(n, world, at, pattern_color.w * amount).
float3 bumped_normal(float3 n, float3 world, float3 at, float height)
{
    float3 dpdx = ddx(world);
    float3 dpdy = ddy(world);
    float scale = (length(dpdx) + length(dpdy)) / max(length(ddx(at)) + length(ddy(at)), 1e-8);
    float dhdx = ddx(height) * scale;
    float dhdy = ddy(height) * scale;
    float3 r1 = cross(dpdy, n);
    float3 r2 = cross(n, dpdx);
    float det = dot(dpdx, r1);
    float3 grad = sign(det) * (dhdx * r1 + dhdy * r2);
    return normalize(abs(det) * n - grad);
}

#endif
