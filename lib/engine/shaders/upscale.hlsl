// Upscaling: a scene drawn at a share of the frame's size is brought up to it with its edges kept,
// by AMD FSR 1's two passes, EASU then RCAS. Also frame generation's warp, which makes a frame from
// the last real one. Each pass reads the picture at t0 space2 and its block at b0 space3. EASU and
// RCAS read through a nearest sampler that clamps, so a texel read at its middle is exactly that
// texel, held at the edges.

#include "upscale_types.hlsli"

Texture2D<float4> picture : register(t0, space2);
SamplerState picture_sampler : register(s0, space2);
Texture2D<float> warp_depth : register(t1, space2);
SamplerState warp_depth_sampler : register(s1, space2);

cbuffer UpscaleUniforms : register(b0, space3)
{
    UpscaleBlock up;
};

struct UpscaleIn
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// Returns the picture's texel at `p`, held at the edges.
float3 up_fetch(int2 p)
{
    float w, h;
    picture.GetDimensions(w, h);
    return picture.SampleLevel(picture_sampler, (float2(p) + 0.5) / float2(w, h), 0.0).rgb;
}

// Returns FSR's cheap luma of `c`: green, plus half of red and half of blue.
float up_luma(float3 c)
{
    return c.b * 0.5 + (c.r * 0.5 + c.g);
}

// Adds to `dir` and `len` the edge's direction and how strong it is, from the luma of a pixel's
// cross, weighted by `w`.
void easu_set(inout float2 dir, inout float len, float w, float la, float lb, float lc, float ld, float le)
{
    float dc = ld - lc;
    float cb = lc - lb;
    float len_x = 1.0 / max(max(abs(dc), abs(cb)), 1e-6);
    float dir_x = ld - lb;
    dir.x += dir_x * w;
    len_x = clamp(abs(dir_x) * len_x, 0.0, 1.0);
    len_x *= len_x;
    len += len_x * w;
    float ec = le - lc;
    float ca = lc - la;
    float len_y = 1.0 / max(max(abs(ec), abs(ca)), 1e-6);
    float dir_y = le - la;
    dir.y += dir_y * w;
    len_y = clamp(abs(dir_y) * len_y, 0.0, 1.0);
    len_y *= len_y;
    len += len_y * w;
}

// Adds one tap of the Lanczos-shaped kernel, stretched along the edge, to the sum `ac` and its
// weight `aw`.
void easu_tap(inout float3 ac, inout float aw, float2 off, float2 dir, float2 len, float lob, float clp, float3 c)
{
    float2 v = float2(off.x * dir.x + off.y * dir.y, off.x * -dir.y + off.y * dir.x) * len;
    float d2 = min(dot(v, v), clp);
    float wb = 0.4 * d2 - 1.0;
    float wa = lob * d2 - 1.0;
    wb *= wb;
    wa *= wa;
    wb = 1.5625 * wb - 0.5625;
    float w = wb * wa;
    ac += c * w;
    aw += w;
}

// Returns the upscaled pixel by EASU: twelve taps around the two by two under the pixel, clamped to
// their range so it never rings.
float4 easu_ps(UpscaleIn i) : SV_Target0
{
    float2 pp = (i.position.xy - 0.5) * up.con.xy + up.con.zw;
    float2 fp = floor(pp);
    pp -= fp;
    int2 p = int2(fp);
    float3 bc = up_fetch(p + int2(0, -1));
    float3 cc = up_fetch(p + int2(1, -1));
    float3 ec = up_fetch(p + int2(-1, 0));
    float3 fc = up_fetch(p);
    float3 gc = up_fetch(p + int2(1, 0));
    float3 hc = up_fetch(p + int2(2, 0));
    float3 ic = up_fetch(p + int2(-1, 1));
    float3 jc = up_fetch(p + int2(0, 1));
    float3 kc = up_fetch(p + int2(1, 1));
    float3 lc = up_fetch(p + int2(2, 1));
    float3 nc = up_fetch(p + int2(0, 2));
    float3 oc = up_fetch(p + int2(1, 2));
    float bl = up_luma(bc);
    float cl = up_luma(cc);
    float el = up_luma(ec);
    float fl = up_luma(fc);
    float gl = up_luma(gc);
    float hl = up_luma(hc);
    float il = up_luma(ic);
    float jl = up_luma(jc);
    float kl = up_luma(kc);
    float ll = up_luma(lc);
    float nl = up_luma(nc);
    float ol = up_luma(oc);
    float2 dir = float2(0.0, 0.0);
    float len = 0.0;
    easu_set(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bl, el, fl, gl, jl);
    easu_set(dir, len, pp.x * (1.0 - pp.y), cl, fl, gl, hl, kl);
    easu_set(dir, len, (1.0 - pp.x) * pp.y, fl, il, jl, kl, nl);
    easu_set(dir, len, pp.x * pp.y, gl, jl, kl, ll, ol);
    float dir_r = dot(dir, dir);
    bool zro = dir_r < 1.0 / 32768.0;
    dir_r = zro ? 1.0 : rsqrt(dir_r);
    dir.x = zro ? 1.0 : dir.x;
    dir *= dir_r;
    len = len * 0.5;
    len *= len;
    float stretch = dot(dir, dir) / max(abs(dir.x), abs(dir.y));
    float2 len2 = float2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lob = 0.5 + (0.21 - 0.5) * len;
    float clp = 1.0 / lob;
    float3 ac = float3(0.0, 0.0, 0.0);
    float aw = 0.0;
    easu_tap(ac, aw, float2(0.0, -1.0) - pp, dir, len2, lob, clp, bc);
    easu_tap(ac, aw, float2(1.0, -1.0) - pp, dir, len2, lob, clp, cc);
    easu_tap(ac, aw, float2(-1.0, 1.0) - pp, dir, len2, lob, clp, ic);
    easu_tap(ac, aw, float2(0.0, 1.0) - pp, dir, len2, lob, clp, jc);
    easu_tap(ac, aw, float2(0.0, 0.0) - pp, dir, len2, lob, clp, fc);
    easu_tap(ac, aw, float2(-1.0, 0.0) - pp, dir, len2, lob, clp, ec);
    easu_tap(ac, aw, float2(1.0, 1.0) - pp, dir, len2, lob, clp, kc);
    easu_tap(ac, aw, float2(2.0, 1.0) - pp, dir, len2, lob, clp, lc);
    easu_tap(ac, aw, float2(2.0, 0.0) - pp, dir, len2, lob, clp, hc);
    easu_tap(ac, aw, float2(1.0, 0.0) - pp, dir, len2, lob, clp, gc);
    easu_tap(ac, aw, float2(1.0, 2.0) - pp, dir, len2, lob, clp, oc);
    easu_tap(ac, aw, float2(0.0, 2.0) - pp, dir, len2, lob, clp, nc);
    float3 mn = min(min(fc, gc), min(jc, kc));
    float3 mx = max(max(fc, gc), max(jc, kc));
    return float4(clamp(ac / max(aw, 1e-5), mn, mx), 1.0);
}

// Returns the pixel sharpened by RCAS. The cross around each pixel limits the sharpening so it
// cannot clip, and it backs off on noise.
float4 rcas_ps(UpscaleIn i) : SV_Target0
{
    int2 p = int2(i.position.xy);
    float3 b = up_fetch(p + int2(0, -1));
    float3 d = up_fetch(p + int2(-1, 0));
    float3 e = up_fetch(p);
    float3 f = up_fetch(p + int2(1, 0));
    float3 h = up_fetch(p + int2(0, 1));
    float3 mn4 = min(min(b, d), min(f, h));
    float3 mx4 = max(max(b, d), max(f, h));
    float3 hit_min = min(mn4, e) / (4.0 * mx4 + 1e-5);
    float3 hit_max = (1.0 - max(mx4, e)) / (4.0 * mn4 - 4.0 - 1e-5);
    float3 lobe_c = max(-hit_min, hit_max);
    float lobe = max(-0.1875, min(max(lobe_c.r, max(lobe_c.g, lobe_c.b)), 0.0)) * up.sharp.x;
    float bl = up_luma(b);
    float dl = up_luma(d);
    float el = up_luma(e);
    float fl = up_luma(f);
    float hl = up_luma(h);
    float nz = 0.25 * (bl + dl + fl + hl) - el;
    float rng = max(max(max(bl, dl), max(el, fl)), hl) - min(min(min(bl, dl), min(el, fl)), hl);
    nz = clamp(abs(nz) / max(rng, 1e-5), 0.0, 1.0);
    lobe *= 1.0 - 0.5 * nz;
    return float4((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0), 1.0);
}

cbuffer WarpUniforms : register(b0, space3)
{
    WarpBlock warp;
};

// Returns the spot at `uv` of the last real frame back in the world, through its depth. Where the
// frame saw sky, it is a direction.
float4 warp_lift(float2 uv)
{
    float d = warp_depth.SampleLevel(warp_depth_sampler, uv, 0.0);
    return mul(warp.inv, float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, d, 1.0));
}

// Returns point `p` carried by the first mover it lies inside, around the mover's middle or along
// its blade. A point inside none stays where it is.
float3 warp_carry(float3 p)
{
    for (int i = 0; i < WarpMovers; i++)
    {
        if (i >= (int)warp.n.x) break;
        float4 c = warp.c[i];
        float4 b = warp.b[i];
        float3 q = c.xyz;
        if (b.w > 0.5)
        {
            float3 ab = b.xyz - c.xyz;
            q += ab * clamp(dot(p - c.xyz, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
        }
        float3 d = p - q;
        if (dot(d, d) < c.w * c.w) return p + warp.d[i].xyz;
    }
    return p;
}

// Returns a pixel of the new frame from the spot of the last real one that lands on it. The spot is
// found by a few fixed-point steps, which are exact for a shift and close for a turn or a dolly.
float4 warp_ps(UpscaleIn i) : SV_Target0
{
    float2 s = i.uv;
    for (int k = 0; k < 3; k++)
    {
        float4 w = warp_lift(s);
        float4 q = abs(w.w) > 1e-9 ? float4(warp_carry(w.xyz / w.w), 1.0) : w;
        float4 c = mul(warp.cur, q);
        if (c.w <= 1e-5) break;
        float2 at = float2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
        s = clamp(s + i.uv - at, float2(0.0, 0.0), float2(1.0, 1.0));
    }
    return float4(picture.SampleLevel(picture_sampler, s, 0.0).rgb, 1.0);
}
