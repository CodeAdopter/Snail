// Written by snailc from what scene_look.snail marks @hlsl. Change it there, not here.
#ifndef SNAIL_SCENE_TYPES_HLSLI
#define SNAIL_SCENE_TYPES_HLSLI

#define MaxShadowMaps 4

#define BoundShadowMaps 3

#define MaxLamps 4

struct SceneFrame
{
    float4x4 view_projection;
    float4 eye;
    float4 ahead;
    float4x4 shadow_matrix[4];
    float4 shadow_push[4];
};

struct Lighting
{
    float4 sun_direction;
    float4 sun_color;
    float4 sky_color;
    float4 ground_color;
    float4 fog_color;
    float4 fog;
    float4 shadow[4];
    float4 eye;
    float4 height_fog;
    float4 height_fog_drift;
    float4 height_fog_color;
    float4 lamps[4];
    float4 lamp_colors[4];
    float4 lamp_aims[4];
    float4 lamp_room;
    float4 sun_through;
    float4x4 last_shadow_matrix;
    float4 last_shadow_push;
};

#endif
