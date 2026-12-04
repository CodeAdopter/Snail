// Sculpted models drawn as meshes (lib/game/sculpted.snail): three's standard material, lit by the
// sun through shadow map 0 and by the hemisphere, plus what a glossy or metal surface mirrors,
// which three gets from an environment map and a sculpted look has none of: the sky and the ground
// along the reflection, stronger where the surface turns away. Without it metal is black away from
// its highlight. lib/game/shaders/field_view.hlsl lights a field the same way.

#include "engine/shaders/three.hlsli"
#include "engine/shaders/three_standard.hlsli"

// Returns the color of a sculpted look: `material[1]` holds its roughness, its metalness and, in
// `w`, 1 to take the sun's shadow; `material[0].rgb` is the light it gives off.
float4 sculpted_ps(ThreeOut i) : SV_Target0
{
    float4 diffuse = i.color;
    float3 n = normalize(i.normal);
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
