#version 450
layout(location = 0) flat out int instance;
void main()
{
    const vec2 vertices[3] = vec2[3](vec2(-1, -1), vec2(3, -1), vec2(-1, 3));
    gl_Position = vec4(vertices[gl_VertexIndex], 0, 1);
    instance = gl_InstanceIndex;
}
