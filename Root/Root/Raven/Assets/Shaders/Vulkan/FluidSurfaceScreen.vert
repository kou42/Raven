#version 450

// 頂点Bufferを使わず、画面全体を覆う三角形を1枚描く。
// 左上が原点。
layout(location = 0) out vec2 v_Texcoord;

void main()
{
    v_Texcoord = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(v_Texcoord * 2.0 - 1.0, 0.0, 1.0);
}
