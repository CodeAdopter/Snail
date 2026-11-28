// Written by snailc from what ui_shape.snail marks @hlsl. Change it there, not here.
#ifndef SNAIL_UI_TYPES_HLSLI
#define SNAIL_UI_TYPES_HLSLI

#define UiKindBox 0

#define UiKindShadow 1

#define UiKindRing 2

#define UiKindLine 3

#define UiKindCurve 4

#define UiKindImage 5

#define UiKindGlyph 6

#define UiPaintSolid 0

#define UiPaintLinear 1

#define UiPaintRadial 2

#define UiPaintConic 3

#define UiFlagNearest 65536

#define UiFlagInset 131072

#define UiFlagCoverage 262144

#define UiFlagPremultiplied 524288

#define UiFlagRepeat 1048576

#define UiFlagTile 2097152

#define UiFlagCssEffects 4194304

#define UiFlagScreen 8388608

#define UiMatNone 0

#define UiMatDissolve 4

#define UiMatBar 5

#define UiMatCooldown 6

#define UiMatGlow 7

#define UiMatEmboss 8

#define UiMatShine 9

#define UiMatGlass 10

#define UiMatLit 11

#define UiMatMask 13

#define UiRampWidth 256

#define UiRampRows 64

struct UiShape
{
    float4 rect;
    float4 radii;
    float4 geo;
    float4 look;
    float4 mat;
    uint fill;
    uint fill2;
    uint stroke;
    uint kind;
    uint group;
    uint clip;
    uint ramp;
    uint seed;
};

struct UiGroup
{
    float4 x;
    float4 y;
    float4 w;
    float4 ix;
    float4 iy;
    float4 iw;
    float4 z;
    float4 k;
};

struct UiClip
{
    float4 rect;
    float4 radii;
    uint group;
    uint parent;
    float fade_x;
    float fade_y;
    float outside;
};

struct UiLights
{
    float4 ambient;
    float4 sun;
    float4 sun_color;
    float4 pointer;
    float4 pointer_color;
    float4 lamps[4];
    float4 lamp_colors[4];
    float4 clock;
    float4 scene;
    float4 paint;
};

#endif
