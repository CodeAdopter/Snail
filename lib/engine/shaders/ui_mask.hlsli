// A mask as CSS's mask-image with a radial gradient puts one on a box, the shape's colour times the
// alpha of a ramp read out from a middle, so a wheel of rays can fade in from a clear centre and out
// again. Its values are the middle's x and y and the radius the ramp ends at, in the group's units, and the
// ramp's row plus one as UiCanvas.ramp gives it.
#ifndef UI_MASK_HLSLI
#define UI_MASK_HLSLI

float4 ui_mat_mask(UiPixel q)
{
    float t = saturate(length(q.p - q.values.xy) / max(q.values.z, 1e-6));
    float row = max(q.values.w, 1.0);
    float a = ramps.SampleLevel(ramp_sampler, float2((t * (UiRampWidth - 1) + 0.5) / UiRampWidth, (row - 0.5) / UiRampRows), 0).a;
    return q.color * a;
}

#endif
