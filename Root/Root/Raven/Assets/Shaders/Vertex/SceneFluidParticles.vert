#version 430 core

// GPU SPHとGrid Fluidで共通の2 vec4レイアウトを参照する。
layout(std430, binding = 0) readonly buffer FluidParticles { vec4 particleWords[]; };
uniform mat4 u_View;
uniform mat4 u_Projection;

void main()
{
    gl_Position = u_Projection * u_View * vec4(particleWords[uint(gl_VertexID) * 2u].xyz, 1.0);
    gl_PointSize = 5.0;
}
