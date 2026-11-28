// three.js r128's MeshStandardMaterial with no maps and no environment, lit by the sun and the
// hemisphere, its GGX highlight and Lambert diffuse as r128's physical lights work them. Include it
// after three.hlsli.
#ifndef THREE_STANDARD_HLSLI
#define THREE_STANDARD_HLSLI

float three_pow2(float x)
{
    return x * x;
}

float3 three_f_schlick(float3 specular, float dot_lh)
{
    float fresnel = exp2((-5.55473 * dot_lh - 6.98316) * dot_lh);
    return (1.0 - specular) * fresnel + specular;
}

float three_g_ggx_smith_correlated(float alpha, float dot_nl, float dot_nv)
{
    float a2 = three_pow2(alpha);
    float gv = dot_nl * sqrt(a2 + (1.0 - a2) * three_pow2(dot_nv));
    float gl = dot_nv * sqrt(a2 + (1.0 - a2) * three_pow2(dot_nl));
    return 0.5 / max(gv + gl, 1e-6);
}

float three_d_ggx(float alpha, float dot_nh)
{
    float a2 = three_pow2(alpha);
    float denom = three_pow2(dot_nh) * (a2 - 1.0) + 1.0;
    return THREE_RECIPROCAL_PI * a2 / three_pow2(denom);
}

float3 three_specular_ggx(float3 l, float3 v, float3 n, float3 specular, float roughness)
{
    float alpha = three_pow2(roughness);
    float3 h = normalize(l + v);
    float dot_nl = saturate(dot(n, l));
    float dot_nv = saturate(dot(n, v));
    float dot_nh = saturate(dot(n, h));
    float dot_lh = saturate(dot(l, h));
    float3 f = three_f_schlick(specular, dot_lh);
    float g = three_g_ggx_smith_correlated(alpha, dot_nl, dot_nv);
    float d = three_d_ggx(alpha, dot_nh);
    return f * (g * d);
}

// A standard surface of colour diffuse at world point wp facing n, roughness and metalness as the
// material has them, geometry_n the face's own normal whose change across the pixel roughens the
// highlight as r128 does, and the sun's light after its shadow. The light leaving it, before
// emissive and fog.
float3 three_standard(float3 diffuse, float3 n, float3 geometry_n, float3 wp, float roughness, float metalness, float3 sun_color)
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
    float3 indirect = three_hemisphere(n) * (THREE_RECIPROCAL_PI * albedo);
    return direct + indirect + direct_specular;
}

#endif
