#version 330 core

// 球を通り抜ける長さを加算し、水の厚みの目安にする。
in vec2 v_Offset;

// 並びはFluidSurfaceParticle.vertと同じ。
uniform vec4 u_PassConstants[5];

layout(location = 0) out float o_Thickness;

void main()
{
    float radiusSquared = dot(v_Offset, v_Offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    o_Thickness = 2.0 * u_PassConstants[1].x * sqrt(1.0 - radiusSquared);
}
