// Sculpted models drawn as meshes (lib/game/sculpted.snail): three's standard material, lit by the
// sun through shadow map 0 and by the hemisphere, plus what a glossy or metal surface mirrors,
// which three gets from an environment map and a sculpted look has none of: the sky and the ground
// along the reflection, stronger where the surface turns away. Without it metal is black away from
// its highlight. A part's pattern is laid pixel by pixel in the space the part was named in, as the
// field view lays it (lib/game/shaders/field_view.hlsl), so it is as sharp as the screen, however
// few triangles the mesh has, and a bumped look tilts the normal by it, so the light shows the
// pattern in relief.

#include "engine/shaders/three.hlsli"
#include "engine/shaders/three_standard.hlsli"
#include "patterns.hlsli"

// The pattern of the part a mesh draws: its kind (sculpt/look's Pattern, 0 for none), the size of
// its features, its spread and its line (pattern_amount), its color in linear light with, in `w`,
// how far out of the surface it stands (its bump), and the three rows that take a point of the
// mesh's own space into the space the part was named in, each followed by its offset.
cbuffer SculptedPattern : register(b2, space3)
{
    float4 pattern_kind;
    float4 pattern_color;
    float4 to_part0;
    float4 to_part1;
    float4 to_part2;
};

// What a sculpted mesh's pixel works from: three's, and the point in the mesh's own space.
struct SculptedOut
{
    float4 position : SV_Position;
    float3 world : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float4 color : TEXCOORD2;
    float2 uv : TEXCOORD3;
    float depth : TEXCOORD4;
    float4 shadow0 : TEXCOORD5;
    float4 shadow1 : TEXCOORD6;
    float4 shadow2 : TEXCOORD7;
    float3 local : TEXCOORD8;
};

// Places a vertex as three's vertex shader does, and passes on where it is in the mesh's own space.
SculptedOut sculpted_vs(ThreeIn i)
{
    ThreeOut t = three_vs(i);
    SculptedOut o;
    o.position = t.position;
    o.world = t.world;
    o.normal = t.normal;
    o.color = t.color;
    o.uv = t.uv;
    o.depth = t.depth;
    o.shadow0 = t.shadow0;
    o.shadow1 = t.shadow1;
    o.shadow2 = t.shadow2;
    o.local = i.position;
    return o;
}

// Returns the normal `n` of the surface at `world` tilted as if the surface stood out by `height`
// there, in the lengths of the part's space, whose point is `at`: Mikkelsen's surface gradient, from
// how height and place change between neighbouring pixels. The part's lengths are turned into the
// world's after the change is taken, so a part scaled up after it was named bumps deeper.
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

// Returns the color of a sculpted look: `material[1]` holds its roughness, its metalness and, in
// `w`, 1 to take the sun's shadow; `material[0].rgb` is the light it gives off.
float4 sculpted_ps(SculptedOut s) : SV_Target0
{
    ThreeOut i;
    i.position = s.position;
    i.world = s.world;
    i.normal = s.normal;
    i.color = s.color;
    i.uv = s.uv;
    i.depth = s.depth;
    i.shadow0 = s.shadow0;
    i.shadow1 = s.shadow1;
    i.shadow2 = s.shadow2;
    float4 diffuse = i.color;
    float3 n = normalize(i.normal);
    uint kind = (uint)pattern_kind.x;
    if (kind != 0)
    {
        float3 at = float3(dot(to_part0.xyz, s.local) + to_part0.w, dot(to_part1.xyz, s.local) + to_part1.w,
            dot(to_part2.xyz, s.local) + to_part2.w);
        float amount = pattern_amount(kind, at, pattern_kind.y, pattern_kind.z, pattern_kind.w);
        diffuse.rgb = lerp(diffuse.rgb, pattern_color.rgb, amount);
        if (pattern_color.w != 0.0)
            n = bumped_normal(n, s.world, at, pattern_color.w * amount);
    }
    float roughness = material[1].x;
    float metalness = material[1].y;
    float3 sun_color = lights.sun_color.rgb * (material[1].w > 0.5 ? three_shadow(0, i) : 1.0);
    float3 lit = three_standard(diffuse.rgb, n, n, i.world, roughness, metalness, sun_color);
    float3 v = normalize(three_eye() - i.world);
    float3 mirrored = reflect(-v, n);
    float3 specular = lerp(float3(0.04, 0.04, 0.04), diffuse.rgb, metalness);
    float grazing = pow(1.0 - saturate(dot(n, v)), 5.0);
    float3 sheen = specular + (1.0 - specular) * grazing * (1.0 - roughness);
    lit += three_hemisphere(mirrored) * THREE_RECIPROCAL_PI * sheen * (1.0 - roughness * 0.7);
    return float4(three_fog_at(lit + material[0].rgb, i.depth, i.world), diffuse.a);
}
