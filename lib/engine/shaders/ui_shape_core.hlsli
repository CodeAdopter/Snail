// What every UI shape shader shares: the resources, the vertex shader, gradients, and the shape
// itself worked out as a `UiPixel`, which a material then shades. Colors are premultiplied sRGB,
// as written.
#ifndef UI_SHAPE_CORE_HLSLI
#define UI_SHAPE_CORE_HLSLI

#include "ui_types.hlsli"
#include "ui_sdf.hlsli"

cbuffer UiScreen : register(b0, space1)
{
    // 2 over the width and height in pixels, then the first shape of the batch.
    float4 screen;
};

cbuffer UiLightBlock : register(b0, space3)
{
    UiLights lights;
};

StructuredBuffer<UiShape> vs_shapes : register(t0, space0);
StructuredBuffer<UiGroup> vs_groups : register(t1, space0);

Texture2D<float4> atlas : register(t0, space2);
SamplerState atlas_linear : register(s0, space2);
Texture2D<float4> atlas_pixels : register(t1, space2);
SamplerState atlas_nearest : register(s1, space2);
Texture2D<float4> ramps : register(t2, space2);
SamplerState ramp_sampler : register(s2, space2);
Texture2D<float4> glyph_page : register(t3, space2);
SamplerState glyph_sampler : register(s3, space2);
Texture2D<float4> coverage_page : register(t4, space2);
SamplerState coverage_sampler : register(s4, space2);
Texture2D<float4> backdrop : register(t5, space2);
SamplerState backdrop_sampler : register(s5, space2);
Texture2D<float> scene_depth : register(t6, space2);
SamplerState scene_depth_sampler : register(s6, space2);
StructuredBuffer<UiShape> shapes : register(t7, space2);
StructuredBuffer<UiGroup> groups : register(t8, space2);
StructuredBuffer<UiClip> clips : register(t9, space2);

#include "ui_clip.hlsli"

struct ShapeOut
{
    float4 position : SV_Position;
    float2 local : TEXCOORD0;
    nointerpolation uint index : TEXCOORD1;
};

static const float2 UiCorners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };

// Returns the screen position of group `g`'s point `p` before the divide, with `w` as its third
// value.
float3 ui_to_screen(UiGroup g, float2 p)
{
    float3 s = float3(p, 1.0);
    return float3(dot(g.x.xyz, s), dot(g.y.xyz, s), dot(g.w.xyz, s));
}

// Places a corner of a shape's quad, which reaches two pixels past the shape so its soft edge fits.
// The six vertices come from `UiCorners`, and the shape is the batch's first one plus `instance`.
ShapeOut shape_vs(uint vertex : SV_VertexID, uint instance : SV_InstanceID)
{
    ShapeOut o;
    uint index = (uint)screen.z + instance;
    UiShape s = vs_shapes[index];
    UiGroup g = vs_groups[s.group];
    float2 corner = UiCorners[vertex];
    float w = ui_to_screen(g, s.rect.xy + corner * s.rect.zw).z;
    // Reach two pixels past the shape, a pixel being this many of the group's units here.
    float px = sqrt(abs(w * w * w) / max(abs(g.y.w), 1e-20));
    float reach = s.look.w + 2.0 * px;
    float2 local = s.rect.xy - reach + corner * (s.rect.zw + 2.0 * reach);
    // A slanted glyph leans its quad about the baseline, and the pixel shader leans it back.
    float2 placed = local;
    if ((s.kind & 255u) == UiKindGlyph)
        placed.x += (s.radii.z - local.y) * s.radii.y;
    float3 h = ui_to_screen(g, placed);
    o.position = float4(h.x * screen.x - h.z, h.z - h.y * screen.y, 0.0, h.z);
    o.local = placed;
    o.index = index;
    return o;
}

// Returns the premultiplied paint of shape `s` at its point `p`: a solid color, or a linear,
// radial or conic gradient, tiled or repeated if its flags say so. A gradient reads its ramp's row
// if it has one, or else blends its two colors. It is dithered at `pixel`: by Chrome's ordered
// table if `lights.paint.x` is set, or else by gradient noise.
float4 ui_paint(UiShape s, float2 p, float2 pixel)
{
    uint kind = (s.kind >> 8) & 255u;
    float4 a = ui_unpack(s.fill);
    if (kind == UiPaintSolid)
        return ui_premultiply(a);
    bool repeats = (s.kind & UiFlagRepeat) != 0u;
    if (s.kind & UiFlagTile)
    {
        float2 o = s.rect.xy + float2(s.seed & 65535u, s.seed >> 16) / 32.0;
        float2 size = max(s.look.yz, 1e-3);
        float2 d = p - o;
        p = o + d - size * floor(d / size);
    }
    float t;
    if (kind == UiPaintLinear)
    {
        float2 ab = s.geo.zw - s.geo.xy;
        t = dot(p - s.geo.xy, ab) / max(dot(ab, ab), 1e-6);
    }
    else if (kind == UiPaintRadial)
        t = length(p - s.geo.xy) / max(s.geo.z, 1e-6);
    else
    {
        float2 q = p - s.geo.xy;
        t = frac((atan2(q.x, -q.y) - s.geo.z) / UiTau);
        if (repeats)
            t = t * UiTau / max(s.geo.w, 1e-6);
    }
    t = repeats ? frac(t) : saturate(t);
    float4 c;
    if (s.ramp > 0u)
        c = ui_premultiply(ramps.SampleLevel(ramp_sampler, float2((t * (UiRampWidth - 1) + 0.5) / UiRampWidth, ((float)s.ramp - 0.5) / UiRampRows), 0));
    else
        c = lerp(ui_premultiply(a), ui_premultiply(ui_unpack(s.fill2)), t);
    if (lights.paint.x > 0.5)
        c.rgb = clamp(c.rgb + ui_dither_ordered(pixel) / 255.0, 0.0, c.a);
    else
        c.rgb += ui_dither(pixel) / 255.0 * c.a;
    return c;
}

// One pixel of a shape before its material: where it is, how far it is inside the shape's edge,
// how big a pixel is there, and the color the shape gives it.
struct UiPixel
{
    UiShape s;
    float2 p;
    float2 uv;
    float2 pixel;
    float px;
    float d;
    float4 color;
    float4 values;
};

// Works out the pixel of a shape before its material: its place, its distance from the edge, the
// size of a pixel there, and the color that the shape's kind gives it.
UiPixel ui_shape(ShapeOut i)
{
    UiPixel q;
    UiShape s = shapes[i.index];
    q.s = s;
    float2 p = i.local;
    q.p = p;
    q.pixel = i.position.xy;
    q.values = s.mat;
    float px = max(0.5 * (length(ddx(p)) + length(ddy(p))), 1e-6);
    q.px = px;
    q.uv = (p - s.rect.xy) / max(s.rect.zw, 1e-6);
    uint kind = s.kind & 255u;
    float2 half = s.rect.zw * 0.5;
    float2 center = s.rect.xy + half;
    float4 color = float4(1.0, 0.0, 1.0, 1.0);
    float dist = ui_round_box(p - center, half, s.radii);
    if (kind == UiKindBox)
    {
        float4 fill = ui_paint(s, p, i.position.xy);
        float inner = ui_cover(dist + s.look.x, px);
        float4 border = ui_premultiply(ui_unpack(s.stroke));
        color = (fill * inner + border * (1.0 - inner)) * ui_cover(dist, px);
    }
    else if (kind == UiKindShadow)
    {
        float4 c = ui_premultiply(ui_unpack(s.fill));
        float sigma = s.look.z;
        float spread = s.look.y;
        if (s.kind & UiFlagInset)
        {
            float2 ih = max(half - spread, 0.001);
            float4 ir = max(s.radii - spread, 0.0);
            float2 o = p - center - s.geo.xy;
            float lit = sigma > 0.05 ? ui_box_shadow(o, ih, sigma, ir) : ui_cover(ui_round_box(o, ih, ir), px);
            color = c * ui_cover(dist, px) * (1.0 - lit);
        }
        else
        {
            float2 o = p - center;
            float lit = sigma > 0.05 ? ui_box_shadow(o, max(half, 0.001), sigma, s.radii) : ui_cover(dist, px);
            // As in CSS, none of the shadow falls under the box that casts it.
            float2 bh = max(half - spread, 0.001);
            float under = ui_cover(ui_round_box(o + s.geo.xy, bh, max(s.radii - spread, 0.0)), px);
            color = c * lit * (1.0 - under);
        }
    }
    else if (kind == UiKindRing)
    {
        float R = min(half.x, half.y);
        float ri = s.radii.x;
        float2 o = p - center;
        float len = length(o);
        dist = ri > 0.0 ? abs(len - (R + ri) * 0.5) - (R - ri) * 0.5 : len - R;
        float sweep = s.radii.z;
        if (sweep < UiTau - 1e-4)
        {
            float m = s.radii.y + sweep * 0.5;
            float2 r = float2(dot(o, float2(cos(m), sin(m))), dot(o, float2(sin(m), -cos(m))));
            float2 sc = float2(sin(sweep * 0.5), cos(sweep * 0.5));
            if (s.radii.w > 0.5 && ri > 0.0)
                dist = ui_arc(r, sc, (R + ri) * 0.5, (R - ri) * 0.5);
            else
                dist = max(dist, ui_wedge(r, sc));
        }
        color = ui_paint(s, p, i.position.xy) * ui_cover(dist, px);
    }
    else if (kind == UiKindLine)
    {
        float w = s.look.x;
        float ww = max(w, px);
        float2 a = s.geo.xy;
        float2 b = s.geo.zw;
        uint cap = (uint)s.radii.x;
        if (cap == 1u)
            dist = ui_segment(p, a, b) - ww * 0.5;
        else
        {
            if (cap == 2u)
            {
                float2 dir = normalize(b - a + float2(1e-9, 0.0));
                a -= dir * w * 0.5;
                b += dir * w * 0.5;
            }
            dist = ui_bar(p, a, b, ww);
        }
        color = ui_premultiply(ui_unpack(s.fill)) * ui_cover(dist, px) * (w / ww);
    }
    else if (kind == UiKindCurve)
    {
        float w = s.look.x;
        float ww = max(w, px);
        dist = ui_bezier(p, s.geo.xy, s.radii.xy, s.geo.zw) - ww * 0.5;
        color = ui_premultiply(ui_unpack(s.fill)) * ui_cover(dist, px) * (w / ww);
    }
    else if (kind == UiKindImage)
    {
        float2 t = saturate(q.uv);
        float2 uv = (s.kind & UiFlagScreen) ? q.p / max(lights.clock.yz, 1.0) : lerp(s.geo.xy, s.geo.zw, t);
        float4 texel = (s.kind & UiFlagNearest) ? atlas_pixels.SampleLevel(atlas_nearest, uv, 0) : atlas.SampleLevel(atlas_linear, uv, 0);
        float4 tint = ui_unpack(s.fill);
        color = ((s.kind & UiFlagPremultiplied) ? texel * ui_premultiply(tint) : ui_premultiply(texel * tint)) * ui_cover(dist, px);
    }
    else if (kind == UiKindGlyph)
    {
        float4 c = ui_premultiply(ui_unpack(s.fill));
        if (s.kind & UiFlagCoverage)
        {
            float2 t = q.uv;
            float inside = all(t == saturate(t)) ? 1.0 : 0.0;
            color = c * coverage_page.SampleLevel(coverage_sampler, lerp(s.geo.xy, s.geo.zw, saturate(t)), 0).r * inside;
        }
        else
        {
            float2 o = float2(p.x - (s.radii.z - p.y) * s.radii.y, p.y);
            float2 t0 = (o - s.rect.xy) / max(s.rect.zw, 1e-6);
            float2 t = saturate(t0);
            // Effects drawn as CSS draws text shadows read the field no nearer its cell's edge
            // than half a texel, so it never blends in the page beyond. Past the cell, the distance
            // runs on outward rather than repeating its edge.
            bool css = (s.kind & UiFlagCssEffects) != 0u;
            float outside = 0.0;
            if (css)
            {
                float2 page;
                glyph_page.GetDimensions(page.x, page.y);
                float2 inset = 0.5 / max(abs(s.geo.zw - s.geo.xy) * page, 1.0);
                t = clamp(t0, inset, 1.0 - inset);
                outside = length((t0 - saturate(t0)) * s.rect.zw);
            }
            float4 m = glyph_page.SampleLevel(glyph_sampler, lerp(s.geo.xy, s.geo.zw, t), 0);
            float range = s.radii.x;
            float blur = s.look.y;
            // A wide blur reads the plain distance, which is smooth far from the glyph where the
            // median is not.
            float sd = (blur > range * 0.15 ? m.a : max(min(m.r, m.g), min(max(m.r, m.g), m.b))) * range - range * 0.5 - outside;
            // Bleed roughens the edge outward in soft lobes with fine fibers, and hardly eats in.
            if (s.radii.w > 0.0)
            {
                float2 n = o / max(range * 0.5, 1e-4) + s.seed * 7.31;
                sd += (0.65 * ui_value_noise(n) + 0.35 * ui_value_noise(n * 3.7) - 0.3) * s.radii.w;
            }
            sd += s.look.z;
            dist = -sd;
            float soft = max(px, blur);
            float fill = saturate(sd / soft + 0.5);
            color = c * fill;
            if (s.look.x > 0.0)
            {
                // Drawn by the true distance, an outline is round at the glyph's corners, as
                // CSS's is. The sharp field's corners would push spikes out through a wide ring.
                float edge = css ? m.a * range - range * 0.5 - outside + s.look.z : sd;
                float ring = saturate((edge + s.look.x) / soft + 0.5);
                color += ui_premultiply(ui_unpack(s.stroke)) * max(ring - fill, 0.0);
            }
        }
    }
    q.d = dist;
    q.color = color;
    return q;
}

// Returns how much of a group's pixel shows past the scene: all of it, or the group's share
// (`g.z.w`) where the scene's depth is nearer than the group's own. Depth is reversed, so nearer
// is more.
float ui_depth_cover(UiGroup g, float2 p, float2 pixel)
{
    if (g.w.w < 0.5 || lights.scene.x < 0.5)
        return 1.0;
    float3 s = float3(p, 1.0);
    float mine = dot(g.z.xyz, s) / max(dot(g.w.xyz, s), 1e-6);
    float scene = scene_depth.SampleLevel(scene_depth_sampler, pixel / max(lights.clock.yz, 1.0), 0.0);
    return scene > mine * 1.0005 ? g.z.w : 1.0;
}

// Returns the finished pixel: `color` cut by its clips and the scene in front of it, then filtered
// and faded by its group. The backdrop is read under a test that never passes, so every UI shader
// keeps it and binds its resources in the same slots, as SDL numbers them by how many a shader
// keeps.
float4 ui_finish(UiPixel q, float4 color)
{
    if (lights.clock.w < -1.0)
        color += backdrop.SampleLevel(backdrop_sampler, q.uv, 0.0);
    UiGroup g = groups[q.s.group];
    color = ui_filter(color, g.ix.w, g.iw.w);
    return color * (ui_clip_cover(q.s.clip, q.pixel) * g.x.w * ui_depth_cover(g, q.p, q.pixel));
}

#endif
