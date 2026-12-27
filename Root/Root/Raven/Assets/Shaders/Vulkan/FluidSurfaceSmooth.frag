#version 450

// 曲率流による奥行きの平滑化。
// W. J. van der Laan, S. Green, M. Sainz,
// "Screen Space Fluid Rendering with Curvature Flow", I3D 2009.
layout(set = 0, binding = 0) uniform sampler2D u_Texture0;
// 並びはFluidSurfaceParticle.vertと同じ。
layout(push_constant) uniform PassConstants
{
    vec4 values[5];
} pass;

layout(location = 0) out float o_Depth;

// 画像の上下が逆でも、上下方向の傾きは符号だけが変わり、結果は同じになる。
// 平らな面での1回の拡散量。0.25を超えると計算が不安定になる。
const float Diffusion = 0.2;

float Fetch(ivec2 pixel, float center)
{
    ivec2 size = textureSize(u_Texture0, 0);
    float depth = texelFetch(u_Texture0, clamp(pixel, ivec2(0), size - 1), 0).r;
    // 奥行きが上限より離れた隣は、別の水面として扱う。
    // 輪郭の外側では傾きを0とし、手前と奥の水面が混ざらないようにする。
    return (depth <= 0.0 || abs(depth - center) > pass.values[1].y) ? center : depth;
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float z = texelFetch(u_Texture0, pixel, 0).r;
    if (z <= 0.0)
    {
        o_Depth = 0.0;
        return;
    }

    float left = Fetch(pixel + ivec2(-1, 0), z);
    float right = Fetch(pixel + ivec2(1, 0), z);
    float down = Fetch(pixel + ivec2(0, -1), z);
    float up = Fetch(pixel + ivec2(0, 1), z);
    float zx = 0.5 * (right - left);
    float zy = 0.5 * (up - down);
    float zxx = right - 2.0 * z + left;
    float zyy = up - 2.0 * z + down;
    float zxy = 0.25 * (Fetch(pixel + ivec2(1, 1), z) - Fetch(pixel + ivec2(-1, 1), z)
        - Fetch(pixel + ivec2(1, -1), z) + Fetch(pixel + ivec2(-1, -1), z));

    vec2 c = 2.0 / (vec2(textureSize(u_Texture0, 0)) * pass.values[0].xy);
    vec2 cc = c * c;
    float d = cc.y * zx * zx + cc.x * zy * zy + cc.x * cc.y * z * z;
    float dx = 2.0 * (cc.y * zx * zxx + cc.x * zy * zxy + cc.x * cc.y * z * zx);
    float dy = 2.0 * (cc.y * zx * zxy + cc.x * zy * zyy + cc.x * cc.y * z * zy);
    float ex = 0.5 * zx * dx - zxx * d;
    float ey = 0.5 * zy * dy - zyy * d;
    float curvature = (c.y * ex + c.x * ey) / pow(d, 1.5);

    // 解像度と距離が変わっても拡散の幅が画素単位でそろうよう、平らな面での係数を打ち消す。
    o_Depth = z - Diffusion * 0.5 * (c.x + c.y) * z * curvature;
}
