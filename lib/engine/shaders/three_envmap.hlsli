// three.js r128's environment light for MeshStandardMaterial with an envMap made by its
// PMREMGenerator. The cube's six faces at every blur level are packed into one texture in three's
// cubeUV layout, as RGBE as its render target keeps them, and read texel by texel.
//
// A texel is looked up by cube_uv_reflection's own arithmetic: the four around a point are blended,
// and two blur levels are mixed by roughness. The light is then added to a standard surface as
// lights_physical and lights_fragment_maps add it: the irradiance from the normal's direction, and
// the radiance from the reflection's. Include it after three_standard.hlsli. The texture's rows run
// as WebGL uploaded them, so its v is three's.
#ifndef THREE_ENVMAP_HLSLI
#define THREE_ENVMAP_HLSLI

#define THREE_CUBEUV_MAX_MIP 8.0
#define THREE_CUBEUV_MIN_MIP 4.0
#define THREE_CUBEUV_MAX_TILE 256.0
#define THREE_CUBEUV_MIN_TILE 16.0

// Returns the RGBE color `v` as linear, as three's RGBEToLinear does, with the shared exponent in
// alpha.
float3 three_rgbe(float4 v)
{
    return v.rgb * exp2(v.a * 255.0 - 128.0);
}

// Returns the face of the cube that direction `d` lands on: 0 to 5 for x, y and z, then minus x, y
// and z.
float three_cube_face(float3 d)
{
    float3 a = abs(d);
    float face = -1.0;
    if (a.x > a.z)
    {
        if (a.x > a.y) face = d.x > 0.0 ? 0.0 : 3.0;
        else face = d.y > 0.0 ? 1.0 : 4.0;
    }
    else
    {
        if (a.z > a.y) face = d.z > 0.0 ? 2.0 : 5.0;
        else face = d.y > 0.0 ? 1.0 : 4.0;
    }
    return face;
}

// Returns where on its face direction `d` lands, from 0 to 1 across and up.
float2 three_cube_face_uv(float3 d, float face)
{
    float2 uv;
    if (face == 0.0) uv = float2(d.z, d.y) / abs(d.x);
    else if (face == 1.0) uv = float2(-d.x, -d.z) / abs(d.y);
    else if (face == 2.0) uv = float2(-d.x, d.y) / abs(d.z);
    else if (face == 3.0) uv = float2(-d.z, d.y) / abs(d.x);
    else if (face == 4.0) uv = float2(-d.x, d.z) / abs(d.y);
    else uv = float2(d.x, d.y) / abs(d.z);
    return 0.5 * (uv + 1.0);
}

// Returns the linear color of the texel at `uv`.
float3 three_cube_texel(Texture2D<float4> env, SamplerState s, float2 uv)
{
    return three_rgbe(env.SampleLevel(s, uv, 0.0));
}

// Returns the color that `direction` sees at blur level `mip_int`, with the four texels around it
// blended, as three's bilinearCubeUV does.
float3 three_cube_bilinear(Texture2D<float4> env, SamplerState s, float3 direction, float mip_int)
{
    float face = three_cube_face(direction);
    float filter_int = max(THREE_CUBEUV_MIN_MIP - mip_int, 0.0);
    mip_int = max(mip_int, THREE_CUBEUV_MIN_MIP);
    float face_size = exp2(mip_int);
    float texel_size = 1.0 / (3.0 * THREE_CUBEUV_MAX_TILE);
    float2 uv = three_cube_face_uv(direction, face) * (face_size - 1.0);
    float2 f = frac(uv);
    uv += 0.5 - f;
    if (face > 2.0)
    {
        uv.y += face_size;
        face -= 3.0;
    }
    uv.x += face * face_size;
    if (mip_int < THREE_CUBEUV_MAX_MIP) uv.y += 2.0 * THREE_CUBEUV_MAX_TILE;
    uv.y += filter_int * 2.0 * THREE_CUBEUV_MIN_TILE;
    uv.x += 3.0 * max(0.0, THREE_CUBEUV_MAX_TILE - 2.0 * face_size);
    uv *= texel_size;
    float3 tl = three_cube_texel(env, s, uv);
    uv.x += texel_size;
    float3 tr = three_cube_texel(env, s, uv);
    uv.y += texel_size;
    float3 br = three_cube_texel(env, s, uv);
    uv.x -= texel_size;
    float3 bl = three_cube_texel(env, s, uv);
    float3 tm = lerp(tl, tr, f.x);
    float3 bm = lerp(bl, br, f.x);
    return lerp(tm, bm, f.y);
}

// Returns the blur level that `roughness` reads, by three's piecewise fit.
float three_roughness_to_mip(float roughness)
{
    float mip = 0.0;
    if (roughness >= 0.8) mip = (1.0 - roughness) * (-1.0 - -2.0) / (1.0 - 0.8) + -2.0;
    else if (roughness >= 0.4) mip = (0.8 - roughness) * (2.0 - -1.0) / (0.8 - 0.4) + -1.0;
    else if (roughness >= 0.305) mip = (0.4 - roughness) * (3.0 - 2.0) / (0.4 - 0.305) + 2.0;
    else if (roughness >= 0.21) mip = (0.305 - roughness) * (4.0 - 3.0) / (0.305 - 0.21) + 3.0;
    else mip = -2.0 * log2(1.16 * roughness);
    return mip;
}

// Returns the light from direction `dir` at `roughness`, with two blur levels mixed, as three's
// textureCubeUV does.
float3 three_texture_cube_uv(Texture2D<float4> env, SamplerState s, float3 dir, float roughness)
{
    float mip = clamp(three_roughness_to_mip(roughness), -2.0, THREE_CUBEUV_MAX_MIP);
    float mip_f = frac(mip);
    float mip_int = floor(mip);
    float3 color0 = three_cube_bilinear(env, s, dir, mip_int);
    if (mip_f == 0.0) return color0;
    float3 color1 = three_cube_bilinear(env, s, dir, mip_int + 1.0);
    return lerp(color0, color1, mip_f);
}

// Returns the scale and bias of the specular BRDF integrated over the hemisphere, by three's
// integrateSpecularBRDF fit.
float2 three_integrate_specular_brdf(float dot_nv, float roughness)
{
    float4 c0 = float4(-1.0, -0.0275, -0.572, 0.022);
    float4 c1 = float4(1.0, 0.0425, 1.04, -0.04);
    float4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * dot_nv)) * r.x + r.y;
    return float2(-1.04, 1.04) * a004 + r.zw;
}

// Returns Schlick's Fresnel term for `f0` with roughness, as three's F_Schlick_RoughnessDependent
// gives it.
float3 three_f_schlick_rough(float3 f0, float dot_nv, float roughness)
{
    float fresnel = exp2((-5.55473 * dot_nv - 6.98316) * dot_nv);
    float3 fr = max(float3(1.0, 1.0, 1.0) - roughness, f0) - f0;
    return fr * fresnel + f0;
}

// Adds to `indirect_diffuse` and `indirect_specular` what the environment gives a standard surface
// facing `n`, seen along `v`, at the map's `intensity`. The albedo, specular color and roughness
// are as lights_physical_fragment works them out. This is RE_IndirectSpecular_Physical's single
// and multiple scattering of the radiance and irradiance.
void three_env_light(Texture2D<float4> env, SamplerState s, float intensity, float3 n, float3 v, float3 albedo, float3 specular, float roughness, inout float3 indirect_diffuse, inout float3 indirect_specular)
{
    float3 irradiance = THREE_PI * three_texture_cube_uv(env, s, n, 1.0) * intensity;
    float3 r = reflect(-v, n);
    r = normalize(lerp(r, n, roughness * roughness));
    float3 radiance = three_texture_cube_uv(env, s, r, roughness) * intensity;
    float dot_nv = saturate(dot(n, v));
    float3 f = three_f_schlick_rough(specular, dot_nv, roughness);
    float2 brdf = three_integrate_specular_brdf(dot_nv, roughness);
    float3 fss_ess = f * brdf.x + brdf.y;
    float ess = brdf.x + brdf.y;
    float ems = 1.0 - ess;
    float3 favg = specular + (1.0 - specular) * 0.047619;
    float3 fms = fss_ess * favg / (1.0 - ems * favg);
    float3 single_scatter = fss_ess;
    float3 multi_scatter = fms * ems;
    float3 cosine = irradiance * THREE_RECIPROCAL_PI;
    float3 diffuse = albedo * (1.0 - (single_scatter + multi_scatter));
    indirect_specular += radiance * single_scatter;
    indirect_specular += multi_scatter * cosine;
    indirect_diffuse += diffuse * cosine;
}

// Returns the light leaving a standard surface lit by the sun, the hemisphere and the environment,
// before emissive and fog. This is `three_standard` with an envMap, its roughness widened by how
// fast `geometry_n` turns across the pixel. `hemi` scales the hemisphere's light, 1 for all of it.
float3 three_standard_env(Texture2D<float4> env, SamplerState s, float intensity, float3 diffuse, float3 n, float3 geometry_n, float3 wp, float roughness, float metalness, float3 sun_color, float3 hemi)
{
    float3 albedo = diffuse * (1.0 - metalness);
    float3 dxy = max(abs(ddx(geometry_n)), abs(ddy(geometry_n)));
    float rough = min(max(roughness, 0.0525) + max(max(dxy.x, dxy.y), dxy.z), 1.0);
    float3 specular = lerp(float3(0.04, 0.04, 0.04), diffuse, metalness);
    float3 v = normalize(three_eye() - wp);
    float3 l = three_sun_way();
    float3 irradiance = saturate(dot(n, l)) * sun_color * THREE_PI;
    float3 direct = irradiance * (THREE_RECIPROCAL_PI * albedo);
    float3 direct_specular = irradiance * three_specular_ggx(l, v, n, specular, rough);
    float3 indirect = three_hemisphere(n) * hemi * (THREE_RECIPROCAL_PI * albedo);
    float3 indirect_specular = float3(0.0, 0.0, 0.0);
    three_env_light(env, s, intensity, n, v, albedo, specular, rough, indirect, indirect_specular);
    return direct + indirect + direct_specular + indirect_specular;
}

#endif
