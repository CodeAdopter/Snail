// Signed distances and coverage for the UI, negative inside. Screen space runs y down and angles
// turn clockwise from the top.
#ifndef UI_SDF_HLSLI
#define UI_SDF_HLSLI

static const float UiTau = 6.2831853;

// Returns the packed RGBA color `c`, one byte per channel from red up, as floats from 0 to 1.
float4 ui_unpack(uint c)
{
    return float4(c & 255u, (c >> 8) & 255u, (c >> 16) & 255u, c >> 24) / 255.0;
}

// Returns `c` with its color multiplied by its alpha.
float4 ui_premultiply(float4 c)
{
    return float4(c.rgb * c.a, c.a);
}

// Returns the premultiplied sRGB color `c` through CSS's saturate filter, then its brightness
// filter. The result is kept no brighter than its alpha allows, as CSS clamps a filtered color.
float4 ui_filter(float4 c, float brightness, float saturation)
{
    if (brightness == 1.0 && saturation == 1.0)
        return c;
    float s = saturation;
    float3 r = float3(0.213 + 0.787 * s, 0.715 - 0.715 * s, 0.072 - 0.072 * s);
    float3 g = float3(0.213 - 0.213 * s, 0.715 + 0.285 * s, 0.072 - 0.072 * s);
    float3 b = float3(0.213 - 0.213 * s, 0.715 - 0.715 * s, 0.072 + 0.928 * s);
    float3 m = float3(dot(r, c.rgb), dot(g, c.rgb), dot(b, c.rgb)) * brightness;
    return float4(clamp(m, 0.0, c.a), c.a);
}

// Returns how much of a pixel is inside a shape, from 0 to 1, given the signed distance `d` and the
// pixel's size `px` in the same units.
float ui_cover(float d, float px)
{
    return saturate(0.5 - d / px);
}

// Returns the signed distance from `p` to a box of half size `b` about the origin. Its corners are
// rounded by `r`, from the top left clockwise.
float ui_round_box(float2 p, float2 b, float4 r)
{
    float radius = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
    radius = min(radius, min(b.x, b.y));
    float2 q = abs(p) - b + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

// Returns the distance from `p` to the segment from `a` to `b`.
float ui_segment(float2 p, float2 a, float2 b)
{
    float2 pa = p - a;
    float2 ba = b - a;
    float h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-12));
    return length(pa - ba * h);
}

// Returns the signed distance from `p` to a bar from `a` to `b` of width `w`, with flat ends.
float ui_bar(float2 p, float2 a, float2 b, float w)
{
    float l = length(b - a);
    float2 d = l > 1e-6 ? (b - a) / l : float2(1.0, 0.0);
    float2 q = p - (a + b) * 0.5;
    q = float2(d.x * q.x + d.y * q.y, -d.y * q.x + d.x * q.y);
    q = abs(q) - float2(l, w) * 0.5;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

// Returns the distance from `pos` to a quadratic curve from `A`, bent toward `B` and ending at
// `C`, by Inigo Quilez's exact method. A curve with no bend is measured as a segment.
float ui_bezier(float2 pos, float2 A, float2 B, float2 C)
{
    float2 a = B - A;
    float2 b = A - 2.0 * B + C;
    if (dot(b, b) < 1e-6)
        return ui_segment(pos, A, C);
    float2 c = a * 2.0;
    float2 d = A - pos;
    float kk = 1.0 / dot(b, b);
    float kx = kk * dot(a, b);
    float ky = kk * (2.0 * dot(a, a) + dot(d, b)) / 3.0;
    float kz = kk * dot(d, a);
    float p = ky - kx * kx;
    float q = kx * (2.0 * kx * kx - 3.0 * ky) + kz;
    float h = q * q + 4.0 * p * p * p;
    float res;
    if (h >= 0.0)
    {
        h = sqrt(h);
        float2 x = (float2(h, -h) - q) * 0.5;
        float2 uv = sign(x) * pow(abs(x), 1.0 / 3.0);
        float t = saturate(uv.x + uv.y - kx);
        float2 e = d + (c + b * t) * t;
        res = dot(e, e);
    }
    else
    {
        float z = sqrt(-p);
        float v = acos(q / (p * z * 2.0)) / 3.0;
        float m = cos(v);
        float n = sin(v) * 1.732050808;
        float2 t = saturate(float2(m + m, -n - m) * z - kx);
        float2 e0 = d + (c + b * t.x) * t.x;
        float2 e1 = d + (c + b * t.y) * t.y;
        res = min(dot(e0, e0), dot(e1, e1));
    }
    return sqrt(res);
}

// Returns the signed distance from `p` to the wedge on either side of the y axis whose half opening
// has the sine and cosine `sc`.
float ui_wedge(float2 p, float2 sc)
{
    p.x = abs(p.x);
    float m = length(p - sc * max(dot(p, sc), 0.0));
    return m * sign(sc.y * p.x - sc.x * p.y);
}

// Returns the signed distance from `p` to a ring of middle radius `ra` and half width `rb`, with
// round ends. It opens on either side of the y axis by the angle whose sine and cosine are `sc`.
float ui_arc(float2 p, float2 sc, float ra, float rb)
{
    p.x = abs(p.x);
    return ((sc.y * p.x > sc.x * p.y) ? length(p - sc * ra) : abs(length(p) - ra)) - rb;
}

// Returns an approximation of the error function of each of `x`'s two values.
float2 ui_erf(float2 x)
{
    float2 s = sign(x);
    float2 a = abs(x);
    x = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    x *= x;
    return s - s / (x * x);
}

// Returns the share of a Gaussian of `sigma` centered on `y` that a box of half size `h` with
// corner radius `r` covers along one row of the box, after Evan Wallace's fast rounded rectangle
// shadows.
float ui_shadow_row(float x, float y, float sigma, float r, float2 h)
{
    float delta = min(h.y - r - abs(y), 0.0);
    float curved = h.x - r + sqrt(max(0.0, r * r - delta * delta));
    float2 integral = 0.5 + 0.5 * ui_erf((x + float2(-curved, curved)) * (0.70710678 / sigma));
    return integral.y - integral.x;
}

// Returns how dark a blurred rounded box of half size `h` about the origin leaves the point `p`,
// from 0 to 1. It sums four rows of `ui_shadow_row`, weighted by the Gaussian, within three sigmas.
float ui_box_shadow(float2 p, float2 h, float sigma, float4 radii)
{
    float r = p.x < 0.0 ? (p.y < 0.0 ? radii.x : radii.w) : (p.y < 0.0 ? radii.y : radii.z);
    r = min(r, min(h.x, h.y));
    float low = p.y - h.y;
    float high = p.y + h.y;
    float start = clamp(-3.0 * sigma, low, high);
    float end = clamp(3.0 * sigma, low, high);
    float step = (end - start) / 4.0;
    float y = start + step * 0.5;
    float value = 0.0;
    [unroll] for (int i = 0; i < 4; i++)
    {
        value += ui_shadow_row(p.x, p.y - y, sigma, r, h) * exp(-(y * y) / (2.0 * sigma * sigma)) * step;
        y += step;
    }
    return value / (2.5066283 * sigma);
}

// Returns a hash of `p`, from 0 to 1.
float ui_hash(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

// Returns smooth value noise at `p`, from 0 to 1, for edges that bleed like ink into paper.
float ui_value_noise(float2 p)
{
    float2 i = floor(p);
    float2 f = p - i;
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = ui_hash(i);
    float b = ui_hash(i + float2(1.0, 0.0));
    float c = ui_hash(i + float2(0.0, 1.0));
    float d = ui_hash(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

// Returns interleaved gradient noise at `pixel`, from -0.5 to 0.5, to break up gradients' 8-bit
// steps.
float ui_dither(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715)))) - 0.5;
}

// Returns Chrome's dither for gradients at `at`, from -0.5 to 0.5: Skia's 8 by 8 ordered table at
// the pixel, kept in bytes as Skia keeps it.
float ui_dither_ordered(float2 at)
{
    uint x = (uint)((int)floor(at.x) & 7);
    uint y = (uint)((int)floor(at.y) & 7);
    uint m = (y & 1u) << 5 | (x & 1u) << 4 | (y & 2u) << 2 | (x & 2u) << 1 | (y & 4u) >> 1 | (x & 4u) >> 2;
    float v = (float)m / 64.0 - 63.0 / 128.0;
    return floor((v + 0.5) * 255.0 + 0.5) / 255.0 - 0.5;
}

#endif
