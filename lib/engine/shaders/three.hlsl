// three.js r128's built-in materials and the shadow maps' depth, over three.hlsli.

#include "three.hlsli"
#include "three_standard.hlsli"
#include "three_envmap.hlsli"

// Returns the color of MeshBasicMaterial: unlit, its color as written, then fogged.
float4 unlit_ps(ThreeOut i) : SV_Target0
{
    float4 diffuse = i.color;
    float3 indirect = float3(1.0, 1.0, 1.0);
    indirect *= diffuse.rgb;
    return float4(three_fog_at(indirect, i.depth, i.world), diffuse.a);
}

// Returns the color of MeshToonMaterial with no gradient map, lit by the sun through shadow map 0
// and by the hemisphere.
float4 toon_ps(ThreeOut i) : SV_Target0
{
    float4 diffuse = i.color;
    float3 n = normalize(i.normal);
    float3 color = lights.sun_color.rgb * three_shadow(0, i);
    float3 irradiance = three_toon_gradient(n, three_sun_way()) * color;
    irradiance *= THREE_PI;
    float3 direct = irradiance * (THREE_RECIPROCAL_PI * diffuse.rgb);
    float3 indirect = three_hemisphere(n) * (THREE_RECIPROCAL_PI * diffuse.rgb);
    return float4(three_fog_at(direct + indirect, i.depth, i.world), diffuse.a);
}

struct LambertOut
{
    float4 position : SV_Position;
    float4 color : TEXCOORD0;
    float depth : TEXCOORD1;
    float3 front : TEXCOORD2;
    float3 indirect : TEXCOORD3;
    float3 world : TEXCOORD4;
};

// Places a vertex of MeshLambertMaterial, which r128 lights per vertex. It works out the sun's
// share of the light and the hemisphere's, before the PI that its BRDF takes back.
LambertOut lambert_vs(ThreeIn i)
{
    LambertOut o;
    float4 world = i.model0 * i.position.x + i.model1 * i.position.y + i.model2 * i.position.z + i.model3;
    o.position = mul(frame.view_projection, world);
    o.color = float4(i.color.rgb * i.tint.rgb, i.color.a * i.tint.a);
    o.depth = dot(world.xyz - frame.eye.xyz, frame.ahead.xyz);
    o.world = world.xyz;
    float3 n = normalize(three_instance_normal(i.normal, i.model0, i.model1, i.model2));
    float dot_nl = dot(n, -vertex_lights.sun_direction.xyz);
    o.front = saturate(dot_nl) * (THREE_PI * vertex_lights.sun_color.rgb);
    o.indirect = lerp(vertex_lights.ground_color.rgb, vertex_lights.sky_color.rgb, 0.5 * n.y + 0.5) * THREE_PI;
    return o;
}

// Returns the color of MeshLambertMaterial from its lit vertices. The material's first value is its
// emissive color.
float4 lambert_ps(LambertOut i) : SV_Target0
{
    float4 diffuse = i.color;
    float3 indirect = i.indirect * (THREE_RECIPROCAL_PI * diffuse.rgb);
    float3 direct = i.front * (THREE_RECIPROCAL_PI * diffuse.rgb);
    float3 outgoing = direct + indirect + material[0].rgb;
    return float4(three_fog_at(outgoing, i.depth, i.world), diffuse.a);
}

struct ShadowIn
{
    float3 position : TEXCOORD0;
    float4 model0 : TEXCOORD1;
    float4 model1 : TEXCOORD2;
    float4 model2 : TEXCOORD3;
    float4 model3 : TEXCOORD4;
};

// Places a shadow caster's vertex for a shadow map's depth. three draws its casters with the plain
// transform, whatever their material moves. The renderer reads only the position from each vertex,
// whatever else it holds.
float4 shadow_vs(ShadowIn i) : SV_Position
{
    float4 world = i.model0 * i.position.x + i.model1 * i.position.y + i.model2 * i.position.z + i.model3;
    return mul(frame.view_projection, world);
}

// Writes nothing but the depth.
void shadow_ps()
{
}

// A shadow map's depth that leaves out its hole: a disc on the ground around `x` and `y`, of radius
// `z`, which the frame carries in `ahead` while that map is drawn. If `w` is -1, it leaves out all
// but the disc instead.
struct HoledShadowOut
{
    float4 position : SV_Position;
    float2 ground : TEXCOORD0;
    nointerpolation float4 hole : TEXCOORD1;
};

// Places a shadow caster's vertex, and passes on its place on the ground and the hole.
HoledShadowOut holed_shadow_vs(ShadowIn i)
{
    HoledShadowOut o;
    float4 world = i.model0 * i.position.x + i.model1 * i.position.y + i.model2 * i.position.z + i.model3;
    o.position = mul(frame.view_projection, world);
    o.ground = world.xz;
    o.hole = frame.ahead;
    return o;
}

// Discards what falls inside the hole, or outside it if `w` is -1. The rest writes its depth.
void holed_shadow_ps(HoledShadowOut i)
{
    if ((distance(i.ground, i.hole.xy) - i.hole.z) * i.hole.w < 0.0) discard;
}

// Returns a soft shadow map's texel: 1 for covered, the depth split over two channels as three
// keeps it, and 1 for something solid or 0 for something light passes into, such as jelly.
float4 soft_texel(float4 p, float solid)
{
    float z = (1.0 - p.z) * 255.0;
    return float4(1.0, floor(z) * (1.0 / 255.0), frac(z), solid);
}

// Writes a soft shadow map's texel for a solid caster.
float4 soft_solid_ps(float4 p : SV_Position) : SV_Target0
{
    return soft_texel(p, 1.0);
}

// Writes a soft shadow map's texel for a caster that light passes into, such as glass.
float4 soft_glass_ps(float4 p : SV_Position) : SV_Target0
{
    return soft_texel(p, 0.0);
}

// Returns the color of MeshStandardMaterial with no maps and no environment. The material's first
// value is its emissive color. The second holds its roughness, its metalness, 1 in `z` for flat
// shading, and 1 in `w` if it takes the sun's shadow.
float4 standard_ps(ThreeOut i) : SV_Target0
{
    float4 diffuse = i.color;
    float3 n = normalize(i.normal);
    if (material[1].z > 0.5) n = normalize(cross(ddx(i.world), -ddy(i.world)));
    float3 sun_color = lights.sun_color.rgb * (material[1].w > 0.5 ? three_shadow(0, i) : 1.0);
    float3 outgoing = three_standard(diffuse.rgb, n, n, i.world, material[1].x, material[1].y, sun_color) + material[0].rgb;
    return float4(three_fog_at(outgoing, i.depth, i.world), diffuse.a);
}

// Returns the color of MeshStandardMaterial with an envMap: three's PMREM cubeUV texture, as the
// material's image read texel by texel. The first two values are as for `standard_ps`, and the
// map's intensity is in the third value's `x`.
float4 standard_env_ps(ThreeOut i) : SV_Target0
{
    float4 diffuse = i.color;
    float3 n = normalize(i.normal);
    if (material[1].z > 0.5) n = normalize(cross(ddx(i.world), -ddy(i.world)));
    float3 sun_color = lights.sun_color.rgb * (material[1].w > 0.5 ? three_shadow(0, i) : 1.0);
    float3 outgoing = three_standard_env(material_texture, material_sampler, material[2].x, diffuse.rgb, n, n, i.world, material[1].x, material[1].y, sun_color, float3(1.0, 1.0, 1.0)) + material[0].rgb;
    return float4(three_fog_at(outgoing, i.depth, i.world), diffuse.a);
}
