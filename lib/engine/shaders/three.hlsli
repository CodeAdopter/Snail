// three.js r128's shading, for ports of games made with it: its lights as its built-in materials
// light them, its shadow maps read with its filters, and its fog. A port's material includes this
// file and draws with `three_vs`, or with a vertex shader of its own that gives `ThreeOut`. It
// builds its fragment shader from these pieces in three's order, so a pixel comes out as the
// game's does.
#ifndef THREE_HLSLI
#define THREE_HLSLI

#include "scene_types.hlsli"

#define THREE_PI 3.141592653589793
#define THREE_RECIPROCAL_PI 0.3183098861837907

cbuffer ThreeFrame : register(b0, space1)
{
    SceneFrame frame;
};

cbuffer ThreeLights : register(b0, space3)
{
    Lighting lights;
};

// The same lights, for a vertex shader, since three's Lambert material lights each vertex.
cbuffer ThreeVertexLights : register(b1, space1)
{
    Lighting vertex_lights;
};

// A material's four values, and its flags. The flags' `x` is 1 for a material that three draws
// with fog off.
cbuffer ThreeMaterial : register(b1, space3)
{
    float4 material[4];
    float4 material_flags;
};

Texture2D<float4> material_texture : register(t0, space2);
SamplerState material_sampler : register(s0, space2);
Texture2D<float> shadow_map0 : register(t1, space2);
SamplerState shadow_sampler0 : register(s1, space2);
Texture2D<float> shadow_map1 : register(t2, space2);
SamplerState shadow_sampler1 : register(s2, space2);
Texture2D<float> shadow_map2 : register(t3, space2);
SamplerState shadow_sampler2 : register(s3, space2);
// The last map comes after a material's three extra images (`MaxExtraTextures`).
Texture2D<float> shadow_map3 : register(t7, space2);
SamplerState shadow_sampler3 : register(s7, space2);

struct ThreeIn
{
    float3 position : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 color : TEXCOORD3;
    float4 model0 : TEXCOORD4;
    float4 model1 : TEXCOORD5;
    float4 model2 : TEXCOORD6;
    float4 model3 : TEXCOORD7;
    float4 tint : TEXCOORD8;
};

// What a three material's pixel works from. `depth` is how far ahead of the camera the point is, as
// three's fog measures it, and each shadow coordinate is where the point falls in that map.
struct ThreeOut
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
};

// Returns the sRGB color `c` decoded to linear.
float3 three_srgb_to_linear(float3 c)
{
    return select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4));
}

// Returns where a point falls in shadow map `k`. The point is moved along its normal `n` by the
// map's normal bias, then into the map, as three's shadowmap_vertex does.
float4 three_shadow_coord(int k, float3 world, float3 n)
{
    float4 p = float4(world + n * frame.shadow_push[k].x, 1.0);
    return mul(frame.shadow_matrix[k], p);
}

// Returns the normal that an instance's matrix gives, as three bends normals for an InstancedMesh:
// each axis divided by its squared length, then turned, which undoes a scale without a full
// inverse.
//
// An axis scaled to nothing, as a thing growing from nothing has for a frame, has no inverse.
// Dividing by its length would make the normal NaN, which bloom spreads into a black square. The
// normal then comes from the cofactors instead, which keep a flattened top facing as it will an
// instant later. If two axes are gone and nothing of it shows, the normal is straight up.
float3 three_instance_normal(float3 n, float4 model0, float4 model1, float4 model2)
{
    float3 m0 = model0.xyz;
    float3 m1 = model1.xyz;
    float3 m2 = model2.xyz;
    float3 len2 = float3(dot(m0, m0), dot(m1, m1), dot(m2, m2));
    if (min(len2.x, min(len2.y, len2.z)) > 1.0e-30)
    {
        float3 k = n / len2;
        return m0 * k.x + m1 * k.y + m2 * k.z;
    }
    float3 c = cross(m1, m2) * n.x + cross(m2, m0) * n.y + cross(m0, m1) * n.z;
    return dot(c, c) > 1.0e-30 ? c : float3(0.0, 1.0, 0.0);
}

// Places a vertex of three's built-in materials, from the engine's `Vertex`. Its color is the
// vertex color times the draw's tint, as three multiplies a material's color by vColor, each
// decoded from sRGB first if `frame.eye.w` says so. It also works out the fog depth and where the
// point falls in the first three shadow maps.
ThreeOut three_vs(ThreeIn i)
{
    ThreeOut o;
    float4 world = i.model0 * i.position.x + i.model1 * i.position.y + i.model2 * i.position.z + i.model3;
    o.position = mul(frame.view_projection, world);
    o.world = world.xyz;
    o.normal = three_instance_normal(i.normal, i.model0, i.model1, i.model2);
    float3 c = i.color.rgb * i.tint.rgb;
    o.color = float4(frame.eye.w > 0.5 ? three_srgb_to_linear(i.color.rgb) * three_srgb_to_linear(i.tint.rgb) : c, i.color.a * i.tint.a);
    o.uv = i.uv;
    o.depth = dot(world.xyz - frame.eye.xyz, frame.ahead.xyz);
    float3 sn = normalize(o.normal);
    o.shadow0 = three_shadow_coord(0, world.xyz, sn);
    o.shadow1 = three_shadow_coord(1, world.xyz, sn);
    o.shadow2 = three_shadow_coord(2, world.xyz, sn);
    return o;
}

// Returns 1 if the point is lit, as three's texture2DCompare decides, and 0 otherwise. It is lit if
// it is no farther from the light than what the map holds. The engine draws its maps with reverse
// Z, so the depth three would hold is 1 minus the map's.
float three_compare(Texture2D<float> map, SamplerState s, float2 uv, float z)
{
    return step(z, 1.0 - map.SampleLevel(s, uv, 0.0));
}

// Returns how lit a point is, from 0 to 1, as three's getShadow gives it for its PCF soft filter:
// nine reads blended by where the point falls between texels. With a radius below 0, it blends the
// nearest four instead, a filter that makes an edge one texel soft. `info` is the map's row of
// `Lighting.shadow`: its size, bias and radius. A point outside the map is lit.
float three_get_shadow(Texture2D<float> map, SamplerState s, float4 info, float4 coord)
{
    float shadow = 1.0;
    float3 c = coord.xyz / coord.w;
    c.z += info.z;
    bool inside = c.x >= 0.0 && c.x <= 1.0 && c.y >= 0.0 && c.y <= 1.0;
    if (inside && c.z <= 1.0)
    {
        float2 texel = float2(1.0, 1.0) / info.xy;
        float dx = texel.x;
        float dy = texel.y;
        float2 uv = c.xy;
        float2 f = frac(uv * info.xy + 0.5);
        uv -= f * texel;
        float z = c.z;
        if (info.w < 0.0)
        {
            shadow = lerp(lerp(three_compare(map, s, uv, z), three_compare(map, s, uv + float2(dx, 0.0), z), f.x), lerp(three_compare(map, s, uv + float2(0.0, dy), z), three_compare(map, s, uv + texel, z), f.x), f.y);
        }
        else
        {
            shadow = (three_compare(map, s, uv, z) + three_compare(map, s, uv + float2(dx, 0.0), z) + three_compare(map, s, uv + float2(0.0, dy), z) + three_compare(map, s, uv + texel, z) + lerp(three_compare(map, s, uv + float2(-dx, 0.0), z), three_compare(map, s, uv + float2(2.0 * dx, 0.0), z), f.x) + lerp(three_compare(map, s, uv + float2(-dx, dy), z), three_compare(map, s, uv + float2(2.0 * dx, dy), z), f.x) + lerp(three_compare(map, s, uv + float2(0.0, -dy), z), three_compare(map, s, uv + float2(0.0, 2.0 * dy), z), f.y) + lerp(three_compare(map, s, uv + float2(dx, -dy), z), three_compare(map, s, uv + float2(dx, 2.0 * dy), z), f.y) + lerp(lerp(three_compare(map, s, uv + float2(-dx, -dy), z), three_compare(map, s, uv + float2(2.0 * dx, -dy), z), f.x), lerp(three_compare(map, s, uv + float2(-dx, 2.0 * dy), z), three_compare(map, s, uv + float2(2.0 * dx, 2.0 * dy), z), f.x), f.y)) * (1.0 / 9.0);
        }
    }
    return shadow;
}

// Returns the last map's shadow at point `world` with normal `n`. Its place in the map is found
// here from the lights rather than carried from the vertex. Returns 1 if the map is not drawn.
float three_last_shadow(float3 world, float3 n)
{
    if (lights.shadow[3].x < 0.5) return 1.0;
    float4 c = mul(lights.last_shadow_matrix, float4(world + n * lights.last_shadow_push.x, 1.0));
    return three_get_shadow(shadow_map3, shadow_sampler3, lights.shadow[3], c);
}

// Returns map `k`'s shadow at the pixel, or 1 if the map is not drawn.
float three_shadow(int k, ThreeOut i)
{
    if (lights.shadow[k].x < 0.5) return 1.0;
    if (k == 0) return three_get_shadow(shadow_map0, shadow_sampler0, lights.shadow[0], i.shadow0);
    if (k == 1) return three_get_shadow(shadow_map1, shadow_sampler1, lights.shadow[1], i.shadow1);
    return three_get_shadow(shadow_map2, shadow_sampler2, lights.shadow[2], i.shadow2);
}

// Returns where the camera is, three's cameraPosition.
float3 three_eye()
{
    return lights.eye.xyz;
}

// Returns the direction to the sun, as three's directional light gives it.
float3 three_sun_way()
{
    return -lights.sun_direction.xyz;
}

// Returns what the hemisphere light gives a surface facing `n`, before the PI that three takes back
// in its BRDF.
float3 three_hemisphere(float3 n)
{
    float w = 0.5 * n.y + 0.5;
    return lerp(lights.ground_color.rgb, lights.sky_color.rgb, w) * THREE_PI;
}

// Returns three's toon ramp with no gradient map, for normal `n` and light direction `l`: two
// tones, split at 0.7 of the way around.
float3 three_toon_gradient(float3 n, float3 l)
{
    float d = dot(n, l);
    float2 coord = float2(d * 0.5 + 0.5, 0.0);
    return coord.x < 0.7 ? float3(0.7, 0.7, 0.7) : float3(1.0, 1.0, 1.0);
}

// Returns the finished color `c` with three's fog over it at `depth`, unless the material has fog
// off.
float3 three_fog(float3 c, float depth)
{
    if (material_flags.x > 0.5 || lights.fog.x < 0.5) return c;
    float k = lights.fog.x < 1.5 ? smoothstep(lights.fog.y, lights.fog.z, depth) : 1.0 - exp(-lights.fog.w * lights.fog.w * depth * depth);
    return lerp(c, lights.fog_color.rgb, k);
}

// Returns a hash of `p`, from 0 to 1. The min keeps the driver from folding the sums that make `p`
// into the dot, which ANGLE's D3D11 never does. The sine would turn a difference in that last bit
// into another hash.
float three_fog_hash(float2 p)
{
    p = min(p, 1.0e30);
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

// Returns smooth value noise at `p`, from 0 to 1.
float three_fog_noise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(three_fog_hash(i), three_fog_hash(i + float2(1.0, 0.0)), f.x), lerp(three_fog_hash(i + float2(0.0, 1.0)), three_fog_hash(i + float2(1.0, 1.0)), f.x), f.y);
}

// Returns the finished color `c` with the ground fog over it at world point `wp`. The fog's density
// falls off by e every so many meters up and is summed from the eye to the point, in banks that
// drift over the ground and even out far off. It applies only under exp2 fog, and not where the
// material has fog off.
float3 three_height_fog(float3 c, float3 wp)
{
    if (material_flags.x > 0.5 || lights.fog.x < 1.5 || lights.fog.w <= 0.0 || lights.height_fog.y <= 0.0) return c;
    float3 eye = three_eye();
    float l = length(wp - eye);
    float a = max((eye.y - lights.height_fog.x) / lights.height_fog.z, -1.5);
    float b = max((wp.y - lights.height_fog.x) / lights.height_fog.z, -1.5);
    float u = b - a;
    float d = lights.height_fog.y * max(l - lights.height_fog_color.w, 0.0) * (abs(u) > 0.001 ? (exp(-a) - exp(-b)) / u : exp(-a));
    float2 p = wp.xz * lights.height_fog_drift.w + lights.height_fog_drift.xy;
    float n = smoothstep(0.2, 0.8, three_fog_noise(p) * 0.65 + three_fog_noise(p * 2.3 + 17.0) * 0.35);
    d *= 1.0 + lights.height_fog_drift.z * (n * 2.0 - 1.0) * (1.0 - smoothstep(80.0, 220.0, l));
    return lerp(c, lights.height_fog_color.rgb, min(1.0 - exp(-d), lights.height_fog.w));
}

// Returns the finished color `c` with the ground fog, then three's fog, over it, at world point
// `wp` and `depth` ahead of the eye.
float3 three_fog_at(float3 c, float depth, float3 wp)
{
    return three_fog(three_height_fog(c, wp), depth);
}

#endif
