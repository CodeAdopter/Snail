// glTF 2.0's materials, metallic-roughness and specular-glossiness, over three.hlsli's sun, shadow,
// hemisphere light and fog. Vertices are placed by three_vs, so a part's color is its vertex color
// times the draw's tint, decoded to linear.
//
// The material's values, from model/model_gpu.snail:
//   material[0]  base color factor, linear RGBA
//   material[1]  emissive color in rgb; the alpha cutoff in w, or below 0 unless the alpha is a mask
//   material[2]  metallic, roughness, normal scale and occlusion strength
//   material[3]  specular color in rgb, for specular-glossiness, and the flags in w
// A texture the material lacks reads as white, which leaves its factor as it is.

#include "three.hlsli"
#include "three_standard.hlsli"

#define GLTF_SPECULAR_GLOSSINESS 1
#define GLTF_NORMAL_MAP 2
#define GLTF_UNLIT 4
#define GLTF_DOUBLE_SIDED 8
#define GLTF_BLEND 16

// The material's own images beyond the base color at t0: after the first three shadow maps come
// the metallic-roughness (or specular-glossiness) image, the normal map and the emissive image,
// then after the last shadow map the occlusion image.
Texture2D<float4> surface_texture : register(t4, space2);
SamplerState surface_sampler : register(s4, space2);
Texture2D<float4> normal_texture : register(t5, space2);
SamplerState normal_sampler : register(s5, space2);
Texture2D<float4> emissive_texture : register(t6, space2);
SamplerState emissive_sampler : register(s6, space2);
Texture2D<float4> occlusion_texture : register(t8, space2);
SamplerState occlusion_sampler : register(s8, space2);

// Returns normal `n` bent by the normal map's tangent-space normal `m`. The tangent frame comes from
// how the position and texture coordinates change across the pixel, so meshes need no tangents.
// glTF's normal maps have green pointing up the image, against the direction v grows.
float3 gltf_bent_normal(float3 n, float3 world, float2 uv, float3 m)
{
    float3 dp1 = ddx(world);
    float3 dp2 = ddy(world);
    float2 duv1 = ddx(uv);
    float2 duv2 = ddy(uv);
    float3 dp2_perp = cross(dp2, n);
    float3 dp1_perp = cross(n, dp1);
    float3 t = dp2_perp * duv1.x + dp1_perp * duv2.x;
    float3 b = dp2_perp * duv1.y + dp1_perp * duv2.y;
    float frame = max(dot(t, t), dot(b, b));
    if (frame <= 1.0e-20) return n;
    float scale = rsqrt(frame);
    return normalize(t * (m.x * scale) - b * (m.y * scale) + n * m.z);
}

// Returns the share of the light around a surface that leaves it as a reflection, by Karis's fit to
// the split-sum lookup, for a surface of reflectance `f0` and `roughness` seen at cosine `dot_nv`.
float3 gltf_environment_brdf(float3 f0, float roughness, float dot_nv)
{
    const float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    float4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * dot_nv)) * r.x + r.y;
    float2 ab = float2(-1.04, 1.04) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}

float4 gltf_ps(ThreeOut i, bool front : SV_IsFrontFace) : SV_Target0
{
    uint flags = (uint)material[3].w;
    float4 base = material_texture.Sample(material_sampler, i.uv) * material[0] * i.color;
    if (material[1].w >= 0.0)
    {
        clip(base.a - material[1].w);
        base.a = 1.0;
    }
    if ((flags & GLTF_BLEND) == 0) base.a = 1.0;
    if (flags & GLTF_UNLIT) return float4(three_fog_at(base.rgb, i.depth, i.world), base.a);

    float3 geometry_n = normalize(i.normal);
    if ((flags & GLTF_DOUBLE_SIDED) && !front) geometry_n = -geometry_n;
    float3 n = geometry_n;
    if (flags & GLTF_NORMAL_MAP)
    {
        float3 m = normal_texture.Sample(normal_sampler, i.uv).xyz * 2.0 - 1.0;
        m.xy *= material[2].z;
        n = gltf_bent_normal(geometry_n, i.world, i.uv, m);
    }

    float4 surface = surface_texture.Sample(surface_sampler, i.uv);
    float3 albedo;
    float3 f0;
    float roughness;
    if (flags & GLTF_SPECULAR_GLOSSINESS)
    {
        f0 = material[3].rgb * surface.rgb;
        roughness = 1.0 - material[2].y * surface.a;
        albedo = base.rgb * (1.0 - max(f0.r, max(f0.g, f0.b)));
    }
    else
    {
        float metallic = saturate(material[2].x * surface.b);
        roughness = material[2].y * surface.g;
        albedo = base.rgb * (1.0 - metallic);
        f0 = lerp(float3(0.04, 0.04, 0.04), base.rgb, metallic);
    }
    // A normal that turns sharply across the pixel roughens the highlight, so it does not sparkle.
    float3 dxy = max(abs(ddx(geometry_n)), abs(ddy(geometry_n)));
    roughness = min(max(roughness, 0.0525) + max(max(dxy.x, dxy.y), dxy.z), 1.0);
    float occlusion = 1.0 + material[2].w * (occlusion_texture.Sample(occlusion_sampler, i.uv).r - 1.0);

    float3 v = normalize(three_eye() - i.world);
    float3 l = three_sun_way();
    float dot_nv = saturate(dot(n, v));
    float3 sun = lights.sun_color.rgb * three_shadow(0, i);
    float3 irradiance = saturate(dot(n, l)) * sun * THREE_PI;
    float3 direct = irradiance * (THREE_RECIPROCAL_PI * albedo + three_specular_ggx(l, v, n, f0, roughness));
    float3 diffuse_light = three_hemisphere(n) * (THREE_RECIPROCAL_PI * albedo);
    float3 reflected = three_hemisphere(reflect(-v, n)) * THREE_RECIPROCAL_PI;
    float3 specular_light = reflected * gltf_environment_brdf(f0, roughness, dot_nv);
    float3 emissive = material[1].rgb * emissive_texture.Sample(emissive_sampler, i.uv).rgb;
    float3 outgoing = direct + (diffuse_light + specular_light) * occlusion + emissive;
    return float4(three_fog_at(outgoing, i.depth, i.world), base.a);
}
