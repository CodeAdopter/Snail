// The renderer's scene pass. Colors arrive as sRGB, as they are written, and are lit in linear
// light into a half-float target that the tone map pass maps to the screen.

// The start of `SceneFrame`. `eye.w` is 1 if colors arrive as sRGB to be lit linear, and 0 if they
// are lit as written.
cbuffer FrameUniforms : register(b0, space1)
{
    float4x4 view_projection;
    float4 eye;
};

// Returns color `c` as it is lit: decoded from sRGB to linear if `eye.w` says so, else as written.
float3 scene_color(float3 c)
{
    return eye.w > 0.5 ? select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4)) : c;
}

cbuffer Lighting : register(b0, space3)
{
    float4 sun_direction;
    float4 sun_color;
    float4 sky_color;
    float4 ground_color;
};

// Returns the sRGB color `c` decoded to linear.
float3 srgb_to_linear(float3 c)
{
    return select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4));
}

struct InstancedIn
{
    float3 position : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float4 color : TEXCOORD3;
    float4 model0 : TEXCOORD4;
    float4 model1 : TEXCOORD5;
    float4 model2 : TEXCOORD6;
    float4 model3 : TEXCOORD7;
    float4 tint : TEXCOORD8;
};

struct SceneOut
{
    float4 position : SV_Position;
    float3 normal : TEXCOORD0;
    float4 color : TEXCOORD1;
    float2 uv : TEXCOORD2;
};

// Places a vertex of an instance in the world and on screen. The instance's model matrix arrives as
// four columns, so a point is the columns weighted by its coordinates.
SceneOut scene_vs(InstancedIn i)
{
    SceneOut o;
    float4 world = i.model0 * i.position.x + i.model1 * i.position.y + i.model2 * i.position.z + i.model3;
    o.position = mul(view_projection, world);
    o.normal = i.model0.xyz * i.normal.x + i.model1.xyz * i.normal.y + i.model2.xyz * i.normal.z;
    o.color = float4(scene_color(i.color.rgb) * scene_color(i.tint.rgb), i.color.a * i.tint.a);
    o.uv = i.uv;
    return o;
}

// Returns the plain material's color: sunlight plus light from the sky above and the ground below,
// blended by where the surface faces.
float4 scene_ps(SceneOut i) : SV_Target0
{
    float3 n = normalize(i.normal);
    float sun = saturate(dot(n, -sun_direction.xyz));
    float3 ambient = lerp(ground_color.rgb, sky_color.rgb, n.y * 0.5 + 0.5);
    return float4(i.color.rgb * (ambient + sun_color.rgb * sun), i.color.a);
}

// Returns the color of a surface lit like the plain material from either side, for cloth and
// leaves. A back face turns its normal around.
float4 two_sided_ps(SceneOut i, bool front : SV_IsFrontFace) : SV_Target0
{
    float3 n = normalize(i.normal) * (front ? 1.0 : -1.0);
    float sun = saturate(dot(n, -sun_direction.xyz));
    float3 ambient = lerp(ground_color.rgb, sky_color.rgb, n.y * 0.5 + 0.5);
    return float4(i.color.rgb * (ambient + sun_color.rgb * sun), i.color.a);
}

struct LineIn
{
    float3 position : TEXCOORD0;
    float4 color : TEXCOORD1;
};

struct LineOut
{
    float4 position : SV_Position;
    float4 color : TEXCOORD0;
};

// Places a line's vertex on screen, with its color as it is lit.
LineOut line_vs(LineIn i)
{
    LineOut o;
    o.position = mul(view_projection, float4(i.position, 1.0));
    o.color = float4(scene_color(i.color.rgb), i.color.a);
    return o;
}

// Returns a line's color, unlit.
float4 line_ps(LineOut i) : SV_Target0
{
    return i.color;
}

// A material's own values, which custom material shaders read after the lighting.
cbuffer MaterialUniforms : register(b1, space3)
{
    float4 material[4];
};

// Returns the color of a material that bands the light into steps, as a cartoon does. It also
// shows how materials plug in. `material[0].x` is the number of steps.
float4 toon_ps(SceneOut i) : SV_Target0
{
    float3 n = normalize(i.normal);
    float sun = saturate(dot(n, -sun_direction.xyz));
    float steps = max(material[0].x, 1.0);
    float banded = floor(sun * steps + 0.5) / steps;
    float3 ambient = lerp(ground_color.rgb, sky_color.rgb, n.y * 0.5 + 0.5);
    return float4(i.color.rgb * (ambient + sun_color.rgb * banded), i.color.a);
}

// Returns the color of plain clay that shows a form as a sculptor checks it. It is lit from the
// view, so every angle of a model sheet is lit alike. The first material row is the direction to
// the eye, and the second the direction to the key light.
float4 clay_ps(SceneOut i) : SV_Target0
{
    float3 n = normalize(i.normal);
    float3 eye = normalize(material[0].xyz);
    float3 key = normalize(material[1].xyz);
    float wrap = saturate((dot(n, key) + 0.3) / 1.3);
    float fill = saturate(dot(n, normalize(eye - key * 0.5))) * 0.22;
    float rim = pow(1.0 - saturate(dot(n, eye)), 3.0) * 0.45;
    float shine = pow(saturate(dot(n, normalize(key + eye))), 30.0) * 0.12;
    float under = saturate(-n.y) * 0.08;
    float3 c = i.color.rgb * (0.12 + 0.78 * wrap + fill - under) + rim * float3(0.85, 0.9, 1.0) + shine;
    return float4(c, 1.0);
}

Texture2D<float4> material_texture : register(t0, space2);
SamplerState material_sampler : register(s0, space2);

// Returns a texture's sRGB color on the surface, such as UI drawn into one. It is lit like the
// plain material as much as `material[0].x` says, and glows as itself for the rest.
float4 textured_ps(SceneOut i) : SV_Target0
{
    float4 t = material_texture.Sample(material_sampler, i.uv);
    float4 c = float4(srgb_to_linear(t.rgb) * i.color.rgb, t.a * i.color.a);
    float3 n = normalize(i.normal);
    float sun = saturate(dot(n, -sun_direction.xyz));
    float3 ambient = lerp(ground_color.rgb, sky_color.rgb, n.y * 0.5 + 0.5);
    float3 lit = c.rgb * (ambient + sun_color.rgb * sun);
    return float4(lerp(c.rgb, lit, saturate(material[0].x)), c.a);
}
