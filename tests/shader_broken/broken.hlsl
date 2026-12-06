// A fragment shader that DXC rejects: it returns a name that is never declared.

float4 broken_ps() : SV_Target0
{
    return missing_color;
}
