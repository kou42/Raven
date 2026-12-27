#version 330 core

// 頂点Bufferを使わず、画面全体を覆う三角形を1枚描く。
out vec2 v_Texcoord;

void main()
{
    v_Texcoord = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(v_Texcoord * 2.0 - 1.0, 0.0, 1.0);
}
