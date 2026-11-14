// A fragment shader reading a cbuffer in space1, where SDL binds only vertex shader uniforms.

cbuffer Frame : register(b0, space1)
{
    float4 eye;
};

float4 ps_main(float4 p : SV_Position) : SV_Target0
{
    return eye;
}
