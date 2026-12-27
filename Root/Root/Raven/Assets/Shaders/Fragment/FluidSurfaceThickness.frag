#version 330 core

// 球を通り抜ける長さを加算し、水の厚みの目安にする。
uniform float u_ParticleRadius;

layout(location = 0) out float o_Thickness;

void main()
{
    vec2 offset = gl_PointCoord * 2.0 - 1.0;
    float radiusSquared = dot(offset, offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    o_Thickness = 2.0 * u_ParticleRadius * sqrt(1.0 - radiusSquared);
}
