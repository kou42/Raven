#version 450

// 球の手前の面までの距離を書き込む。値は視点からの奥行きで、0は水がないことを表す。
layout(location = 0) in vec3 v_Center;
layout(location = 1) in vec2 v_Offset;

// 並びはFluidSurfaceParticle.vertと同じ。
layout(push_constant) uniform PassConstants
{
    vec4 values[5];
} pass;

layout(location = 0) out float o_Depth;

void main()
{
    float radiusSquared = dot(v_Offset, v_Offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    float viewDepth = -(v_Center.z + sqrt(1.0 - radiusSquared) * pass.values[1].x);
    gl_FragDepth = (-pass.values[0].z * viewDepth + pass.values[0].w) / viewDepth * 0.5 + 0.5;
    o_Depth = viewDepth;
}
