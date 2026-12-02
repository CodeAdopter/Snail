// The UI's built-in materials, each shading a `UiPixel` by its four values, and the UI's light.
#ifndef UI_MATERIALS_HLSLI
#define UI_MATERIALS_HLSLI

#include "ui_shape_core.hlsli"
#include "ui_mask.hlsli"

// Returns four octaves of value noise at `p`, from 0 to 1.
float ui_fbm(float2 p)
{
    float v = 0.0;
    float a = 0.5;
    [unroll] for (int i = 0; i < 4; i++)
    {
        v += a * ui_value_noise(p);
        p = p * 2.03 + 17.1;
        a *= 0.5;
    }
    return v / 0.9375;
}

// Returns the light falling at `pixel` on a surface facing `n`, with z out of the screen: the
// ambient light, the sun across the screen, the pointer's light and the lamps.
float3 ui_light(float3 n, float2 pixel)
{
    float3 total = lights.ambient.rgb * lights.ambient.w;
    float3 sun = normalize(float3(lights.sun.xy, max(lights.sun.z, 0.05)));
    total += lights.sun_color.rgb * lights.sun.w * saturate(dot(n, sun));
    if (lights.pointer.w > 0.0)
    {
        float3 to = float3(lights.pointer.xy - pixel, lights.pointer.z * 0.3);
        float fall = saturate(1.0 - length(to.xy) / max(lights.pointer.z, 1.0));
        total += lights.pointer_color.rgb * lights.pointer.w * fall * fall * saturate(dot(n, normalize(to)));
    }
    int count = (int)lights.clock.w;
    for (int k = 0; k < 4 && k < count; k++)
    {
        float4 lamp = lights.lamps[k];
        float3 to = float3(lamp.xy - pixel, lamp.z * 0.3);
        float fall = saturate(1.0 - length(to.xy) / max(lamp.z, 1.0));
        total += lights.lamp_colors[k].rgb * lamp.w * fall * fall * saturate(dot(n, normalize(to)));
    }
    return total;
}

// Returns the surface's normal where it rises from its edge to full height over `depth` units
// inside, as steeply as `steep` says. A negative `steep` carves it in instead.
float3 ui_bevel(UiPixel q, float depth, float steep)
{
    float h = smoothstep(0.0, depth, -q.d);
    return normalize(float3(-ddx(h) * steep, -ddy(h) * steep, 1.0));
}

// Returns the color of a shape shown or hidden through noise, with the cut's edge burning in the
// stroke color. Its values: the amount, from 0 shown to 1 gone; the burning edge's width; the
// noise's scale; and its seed.
float4 ui_mat_dissolve(UiPixel q)
{
    float n = ui_fbm(q.p / (14.0 * max(q.values.z, 0.1)) + q.values.w);
    float cut = q.values.x * 1.1 - 0.05;
    float keep = smoothstep(cut, cut + 0.02, n);
    float burn = smoothstep(cut + max(q.values.y, 0.001), cut, n) * keep;
    float4 c = q.color * keep;
    return lerp(c, ui_premultiply(ui_unpack(q.s.stroke)) * q.color.a * keep, burn);
}

// Returns the color of a health or stamina bar: liquid filling it to its value with a wave on its
// edge, the trail of what was just lost behind it in the stroke color, the empty part in the
// gradient's second color, and a beat when low. Its values: the value, the trail, the beat and the
// wave.
float4 ui_mat_bar(UiPixel q)
{
    float time = lights.clock.x;
    float value = saturate(q.values.x);
    float trail = saturate(max(q.values.y, value));
    float x = q.uv.x;
    float y = q.uv.y;
    float edge = value + (sin(y * 9.0 + time * 4.0) * 0.012 + sin(y * 23.0 - time * 7.0) * 0.005) * q.values.w * (value > 0.001 && value < 0.999 ? 1.0 : 0.0);
    float step = q.px / max(q.s.rect.z, 1e-4);
    float fill = saturate((edge - x) / step + 0.5);
    float lag = saturate((trail - x) / step + 0.5) * (1.0 - fill);
    float4 back = ui_premultiply(ui_unpack(q.s.fill2));
    float4 front = ui_premultiply(ui_unpack(q.s.fill));
    float4 lost = ui_premultiply(ui_unpack(q.s.stroke));
    front.rgb *= 1.0 + 0.25 * (0.5 - y);
    front.rgb += exp(-abs(x - edge) / (step * 1.5)) * 0.35 * front.a;
    float beat = q.values.z * (0.5 + 0.5 * sin(time * 9.0));
    front.rgb = lerp(front.rgb, front.a, beat * 0.4);
    float4 c = back * (1.0 - fill - lag) + lost * lag + front * fill;
    c.rgb += smoothstep(0.55, 0.05, y) * 0.16 * c.a;
    return c * ui_cover(q.d, q.px);
}

// Returns the color of a cooldown's dark sweep over an icon, with a bright line at its leading
// edge. Its values: the share of the wait still to go, and the line's brightness.
float4 ui_mat_cooldown(UiPixel q)
{
    float left = saturate(q.values.x);
    float2 o = q.p - (q.s.rect.xy + q.s.rect.zw * 0.5);
    float u = frac(atan2(o.x, -o.y) / UiTau);
    float r = length(o);
    float lead = (left - u) * r * UiTau;
    float dark = left >= 0.999 ? 1.0 : saturate(lead / q.px + 0.5) * (left > 0.001 ? 1.0 : 0.0);
    float shine = left > 0.001 && left < 0.999 ? exp(-abs(lead) / (q.px * 1.2)) * q.values.y : 0.0;
    float4 c = ui_premultiply(ui_unpack(q.s.fill)) * dark + float4(1.0, 1.0, 1.0, 1.0) * shine * 0.7;
    return c * ui_cover(q.d, q.px);
}

// Returns the shape's color with a glow around it in the stroke color, falling off over the radius.
// The glow is added to what is behind as much as `add` says, and beats if `pulse` is above zero.
// Its values: the radius, the strength, `add` and `pulse`.
float4 ui_mat_glow(UiPixel q)
{
    float beat = q.values.w > 0.0 ? 0.75 + 0.25 * sin(lights.clock.x * q.values.w) : 1.0;
    float halo = exp(-max(q.d, 0.0) / max(q.values.x, 1.0) * 2.2) * q.values.y * beat * (1.0 - ui_cover(q.d, q.px));
    float4 glow = ui_premultiply(ui_unpack(q.s.stroke)) * halo;
    return float4(q.color.rgb + glow.rgb, q.color.a + glow.a * (1.0 - saturate(q.values.z)));
}

// Returns the color of a shape raised from its edge and lit by the UI's light, with a glint where
// it faces the sun. A steepness below zero carves it in instead. Its values: the depth, the
// steepness and the gloss.
float4 ui_mat_emboss(UiPixel q)
{
    float steep = q.values.y < 0.0 ? min(q.values.y, -0.1) : max(q.values.y, 0.1);
    float3 n = ui_bevel(q, max(q.values.x, 0.5), steep);
    float4 c = q.color;
    c.rgb *= ui_light(n, q.pixel);
    float3 sun = normalize(float3(lights.sun.xy, max(lights.sun.z, 0.05)));
    c.rgb += pow(saturate(dot(n, normalize(sun + float3(0.0, 0.0, 1.0)))), 40.0) * q.values.z * lights.sun.w * c.a;
    return c;
}

// Returns the shape's color with a band of light sweeping across it now and then. Its values: the
// speed, the width, the strength and the angle.
float4 ui_mat_shine(UiPixel q)
{
    float2 dir = float2(cos(q.values.w), sin(q.values.w));
    float t = dot(q.uv - 0.5, dir) + 0.5;
    float at = frac(lights.clock.x * q.values.x) * 2.4 - 0.7;
    float band = exp(-pow((t - at) / max(q.values.y, 0.01), 2.0));
    float4 c = q.color;
    c.rgb += band * q.values.z * c.a;
    return c;
}

// Returns the color of frosted glass: what is behind, blurred and bent by the pane's swell, tinted
// by its fill, with a bright rim and the box's own border. Its values: the blur from 0 to 6, the
// bending, the rim, and the color boost.
float4 ui_mat_glass(UiPixel q)
{
    float h = smoothstep(0.0, 20.0, -q.d);
    float2 swell = float2(ddx(h), ddy(h));
    float2 size = max(lights.clock.yz, float2(1.0, 1.0));
    float2 uv = (q.pixel - swell * q.values.y * 40.0) / size;
    float level = clamp(q.values.x, 0.0, 6.0);
    float2 texel = exp2(level) / size;
    float4 behind = 0.25 * (backdrop.SampleLevel(backdrop_sampler, uv + float2(texel.x, texel.y) * 0.5, level) + backdrop.SampleLevel(backdrop_sampler, uv + float2(-texel.x, texel.y) * 0.5, level) + backdrop.SampleLevel(backdrop_sampler, uv + float2(texel.x, -texel.y) * 0.5, level) + backdrop.SampleLevel(backdrop_sampler, uv - texel * 0.5, level));
    float grey = dot(behind.rgb, float3(0.299, 0.587, 0.114));
    behind.rgb = max(lerp(grey.xxx, behind.rgb, 1.0 + q.values.w), 0.0);
    float4 tint = ui_paint(q.s, q.p, q.pixel);
    float3 col = behind.rgb * (1.0 - tint.a) + tint.rgb;
    col += exp(-max(-q.d, 0.0) / 1.8) * q.values.z;
    float cover = ui_cover(q.d, q.px);
    float inner = ui_cover(q.d + q.s.look.x, q.px);
    float4 border = ui_premultiply(ui_unpack(q.s.stroke));
    return float4(col, 1.0) * inner * cover + border * (cover - inner);
}

// Returns the shape's color lit flat by the UI's light, as a HUD panel catches the scene's sun and
// fires. Its value: how much.
float4 ui_mat_lit(UiPixel q)
{
    float4 c = q.color;
    c.rgb *= lerp(float3(1.0, 1.0, 1.0), ui_light(float3(0.0, 0.0, 1.0), q.pixel), saturate(q.values.x));
    return c;
}

// Returns the pixel's color through the material its shape's kind names, or its plain color if it
// has none.
float4 ui_apply_material(UiPixel q)
{
    uint m = q.s.kind >> 24;
    if (m == UiMatDissolve) return ui_mat_dissolve(q);
    if (m == UiMatBar) return ui_mat_bar(q);
    if (m == UiMatCooldown) return ui_mat_cooldown(q);
    if (m == UiMatGlow) return ui_mat_glow(q);
    if (m == UiMatEmboss) return ui_mat_emboss(q);
    if (m == UiMatShine) return ui_mat_shine(q);
    if (m == UiMatGlass) return ui_mat_glass(q);
    if (m == UiMatLit) return ui_mat_lit(q);
    if (m == UiMatMask) return ui_mat_mask(q);
    return q.color;
}

#endif
