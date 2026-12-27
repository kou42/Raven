#version 330 core

// 粒子を、画面上で球の投影と同じ大きさの正方形として描く。
layout(location = 0) in vec3 a_Position;

uniform mat4 u_View;
uniform mat4 u_Projection;
uniform float u_ParticleRadius;
uniform float u_TargetHeight;

out vec3 v_Center;

void main()
{
    vec4 center = u_View * vec4(a_Position, 1.0);
    v_Center = center.xyz;
    gl_Position = u_Projection * center;
    gl_PointSize = u_TargetHeight * u_Projection[1][1] * u_ParticleRadius / max(-center.z, 0.0001);
}
