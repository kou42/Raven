#version 430 core

out vec4 o_Color;

void main()
{
    vec2 center = gl_PointCoord * 2.0 - 1.0;
    if (dot(center, center) > 1.0)
    {
        discard;
    }
    o_Color = vec4(0.10, 0.80, 0.95, 1.0);
}
