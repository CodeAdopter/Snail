// Clipping for the UI's shaders. The including file declares `groups` and `clips`.
#ifndef UI_CLIP_HLSLI
#define UI_CLIP_HLSLI

// Returns how much of the screen pixel at `pixel` the clip `c` and the clips that hold it let
// through, from 0 to 1. Clip 0 is none.
float ui_clip_cover(uint c, float2 pixel)
{
    float cover = 1.0;
    [loop] for (int k = 0; k < 16 && c != 0u; k++)
    {
        UiClip cl = clips[c];
        UiGroup g = groups[cl.group];
        float3 s = float3(pixel, 1.0);
        float w = dot(g.iw.xyz, s);
        float2 q = float2(dot(g.ix.xyz, s), dot(g.iy.xyz, s)) / w;
        // The screen-to-group map grows area by its determinant over w cubed.
        float px = sqrt(abs(g.iy.w) / max(abs(w * w * w), 1e-20));
        float2 half = cl.rect.zw * 0.5;
        float inside = ui_cover(ui_round_box(q - cl.rect.xy - half, half, cl.radii), max(px, 1e-6));
        // A hole keeps what lies outside its rect.
        cover *= cl.outside > 0.5 ? 1.0 - inside : inside;
        // A scrolling list's edges fade out over their fade.
        float2 edge = min(q - cl.rect.xy, cl.rect.xy + cl.rect.zw - q);
        if (cl.fade_x > 0.0) cover *= smoothstep(0.0, cl.fade_x, edge.x);
        if (cl.fade_y > 0.0) cover *= smoothstep(0.0, cl.fade_y, edge.y);
        c = cl.parent;
    }
    return cover;
}

#endif
