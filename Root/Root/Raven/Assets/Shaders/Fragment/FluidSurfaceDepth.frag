#version 330 core

// 球の手前の面までの距離を書き込む。値は視点からの奥行きで、0は水がないことを表す。
in vec3 v_Center;
in vec2 v_Offset;

// 並びはFluidSurfaceParticle.vertと同じ。
uniform vec4 u_PassConstants[5];

layout(location = 0) out float o_Depth;

void main()
{
    float radiusSquared = dot(v_Offset, v_Offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    float viewDepth = -(v_Center.z + sqrt(1.0 - radiusSquared) * u_PassConstants[1].x);
    gl_FragDepth = (-u_PassConstants[0].z * viewDepth + u_PassConstants[0].w) / viewDepth * 0.5 + 0.5;
    o_Depth = viewDepth;
}
