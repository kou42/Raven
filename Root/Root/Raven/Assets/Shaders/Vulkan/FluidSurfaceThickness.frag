#version 450

// 球を通り抜ける長さを加算し、水の厚みの目安にする。
layout(location = 1) in vec2 v_Offset;

// 並びはFluidSurfaceParticle.vertと同じ。
layout(push_constant) uniform PassConstants
{
    vec4 values[5];
} pass;

layout(location = 0) out float o_Thickness;

void main()
{
    float radiusSquared = dot(v_Offset, v_Offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    o_Thickness = 2.0 * pass.values[1].x * sqrt(1.0 - radiusSquared);
}
