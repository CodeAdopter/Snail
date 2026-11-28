// The UI's paths as triangles, their edges already softened by a clear fringe.

#include "ui_types.hlsli"
#include "ui_sdf.hlsli"

cbuffer UiScreen : register(b0, space1)
{
    float4 screen;
};

cbuffer UiLightBlock : register(b0, space3)
{
    UiLights lights;
};

StructuredBuffer<UiGroup> vs_groups : register(t0, space0);
Texture2D<float> scene_depth : register(t0, space2);
SamplerState scene_depth_sampler : register(s0, space2);
StructuredBuffer<UiGroup> groups : register(t1, space2);
StructuredBuffer<UiClip> clips : register(t2, space2);

#include "ui_clip.hlsli"

struct MeshIn
{
    float2 position : TEXCOORD0;
    float4 color : TEXCOORD1;
    float2 meta : TEXCOORD2;
};

struct MeshOut
{
    float4 position : SV_Position;
    float4 color : TEXCOORD0;
    nointerpolation uint2 meta : TEXCOORD1;
    float2 local : TEXCOORD2;
};

MeshOut mesh_vs(MeshIn v)
{
    MeshOut o;
    uint2 meta = uint2(v.meta);
    UiGroup g = vs_groups[meta.x];
    float3 s = float3(v.position, 1.0);
    float3 h = float3(dot(g.x.xyz, s), dot(g.y.xyz, s), dot(g.w.xyz, s));
    o.position = float4(h.x * screen.x - h.z, h.z - h.y * screen.y, 0.0, h.z);
    o.color = v.color;
    o.meta = meta;
    o.local = v.position;
    return o;
}

float4 mesh_ps(MeshOut i) : SV_Target0
{
    UiGroup g = groups[i.meta.x];
    float shown = 1.0;
    if (g.w.w > 0.5 && lights.scene.x > 0.5)
    {
        float3 s = float3(i.local, 1.0);
        float mine = dot(g.z.xyz, s) / max(dot(g.w.xyz, s), 1e-6);
        shown = scene_depth.SampleLevel(scene_depth_sampler, i.position.xy / max(lights.clock.yz, 1.0), 0.0) > mine * 1.0005 ? g.z.w : 1.0;
    }
    return ui_filter(ui_premultiply(i.color), g.ix.w, g.iw.w) * (ui_clip_cover(i.meta.y, i.position.xy) * g.x.w * shown);
}
