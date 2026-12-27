#version 450

// 粒子を、球の投影と同じ大きさの正方形として描く。正方形はCPUで4頂点に展開してある。
layout(location = 0) in vec3 a_Center;
// 中心から見た角の向き。上が正で、各成分は-1か1。
layout(location = 2) in vec2 a_Corner;

// values[0] : Projectionの(0,0)、(1,1)、(2,2)、(2,3)。左右上下が対称な透視投影だけを扱う。
// values[1] : 粒子の半径、奥行きの差の上限
// values[2] : 視点座標での光源の向き
// values[3] : 視点座標での空の向き
layout(push_constant) uniform PassConstants
{
    vec4 values[5];
} pass;

layout(location = 0) out vec3 v_Center;
layout(location = 1) out vec2 v_Offset;

void main()
{
    v_Center = a_Center;
    v_Offset = a_Corner;
    vec3 position = a_Center + vec3(a_Corner * pass.values[1].x, 0.0);
    vec4 projection = pass.values[0];
    vec4 clip = vec4(projection.xy * position.xy, projection.z * position.z + projection.w, -position.z);
    // Vulkanは画面の下向きがYの正、深度の範囲が0から1。
    gl_Position = vec4(clip.x, -clip.y, 0.5 * (clip.z + clip.w), clip.w);
}
