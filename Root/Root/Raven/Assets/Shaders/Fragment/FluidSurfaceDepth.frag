#version 330 core

// 球の手前の面までの距離を書き込む。値は視点からの奥行きで、0は水がないことを表す。
in vec3 v_Center;

uniform mat4 u_Projection;
uniform float u_ParticleRadius;

layout(location = 0) out float o_Depth;

void main()
{
    vec2 offset = vec2(gl_PointCoord.x, 1.0 - gl_PointCoord.y) * 2.0 - 1.0;
    float radiusSquared = dot(offset, offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    vec3 position = v_Center + vec3(offset, sqrt(1.0 - radiusSquared)) * u_ParticleRadius;
    vec4 clip = u_Projection * vec4(position, 1.0);
    gl_FragDepth = clip.z / clip.w * 0.5 + 0.5;
    o_Depth = -position.z;
}
