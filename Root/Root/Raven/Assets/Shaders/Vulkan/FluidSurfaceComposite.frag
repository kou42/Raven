#version 450

// 平滑化した奥行きから水面の向きを求め、描画済みのSceneへ重ねる。
layout(location = 0) in vec2 v_Texcoord;

// 0は平滑化した奥行き、1は厚み。
layout(set = 0, binding = 0) uniform sampler2D u_Texture0;
layout(set = 1, binding = 0) uniform sampler2D u_Texture1;
// 並びはFluidSurfaceParticle.vertと同じ。
layout(push_constant) uniform PassConstants
{
    vec4 values[5];
} pass;

layout(location = 0) out vec4 o_Color;

// 水のある画素だけを使って補間する。水がないときは0を返す。
float SampleDepth(vec2 texcoord)
{
    ivec2 size = textureSize(u_Texture0, 0);
    vec2 position = texcoord * vec2(size) - 0.5;
    ivec2 base = ivec2(floor(position));
    vec2 blend = fract(position);
    float depths[4];
    float weights[4];
    float coverage = 0.0;
    float reference = 0.0;
    float largest = 0.0;
    for (int index = 0; index < 4; ++index)
    {
        ivec2 offset = ivec2(index & 1, index >> 1);
        depths[index] = texelFetch(u_Texture0, clamp(base + offset, ivec2(0), size - 1), 0).r;
        vec2 weight = mix(1.0 - blend, blend, vec2(offset));
        weights[index] = depths[index] > 0.0 ? weight.x * weight.y : 0.0;
        coverage += weights[index];
        if (weights[index] > largest)
        {
            largest = weights[index];
            reference = depths[index];
        }
    }
    if (coverage < 0.5)
    {
        return 0.0;
    }
    float sum = 0.0;
    float total = 0.0;
    for (int index = 0; index < 4; ++index)
    {
        if (weights[index] > 0.0 && abs(depths[index] - reference) <= pass.values[1].y)
        {
            sum += depths[index] * weights[index];
            total += weights[index];
        }
    }
    return sum / total;
}

vec3 GetPosition(vec2 texcoord, float depth)
{
    return vec3(vec2(texcoord.x * 2.0 - 1.0, 1.0 - texcoord.y * 2.0) / pass.values[0].xy * depth, -depth);
}

// 輪郭をまたがない側の隣を使い、水面に沿った方向を求める。
vec3 GetTangent(vec2 offset, vec3 center, float depth)
{
    float before = SampleDepth(v_Texcoord - offset);
    float after = SampleDepth(v_Texcoord + offset);
    bool hasBefore = before > 0.0 && abs(before - depth) <= pass.values[1].y;
    bool hasAfter = after > 0.0 && abs(after - depth) <= pass.values[1].y;
    if (hasAfter && (hasBefore == false || abs(after - depth) <= abs(before - depth)))
    {
        return GetPosition(v_Texcoord + offset, after) - center;
    }
    if (hasBefore)
    {
        return center - GetPosition(v_Texcoord - offset, before);
    }
    return GetPosition(v_Texcoord + offset, depth) - center;
}

void main()
{
    vec3 lightDirection = pass.values[2].xyz;
    vec3 upDirection = pass.values[3].xyz;
    float depth = SampleDepth(v_Texcoord);
    if (depth <= 0.0)
    {
        discard;
    }
    vec3 position = GetPosition(v_Texcoord, depth);
    vec2 texel = 1.0 / vec2(textureSize(u_Texture0, 0));
    vec3 tangent = GetTangent(vec2(texel.x, 0.0), position, depth);
    // 画像の行は下向きに進むため、視点座標の上へ向く差分にする。
    vec3 bitangent = GetTangent(vec2(0.0, -texel.y), position, depth);
    vec3 normal = normalize(cross(tangent, bitangent));
    vec3 view = normalize(-position);

    // 通常の深度テストで手前の物体に隠れるよう、水面の深度を書き込む。
    gl_FragDepth = (-pass.values[0].z * depth + pass.values[0].w) / depth * 0.5 + 0.5;

    float thickness = texture(u_Texture1, v_Texcoord).r;
    float absorption = 1.0 - exp(-0.8 * thickness);
    vec3 water = mix(vec3(0.30, 0.66, 0.78), vec3(0.03, 0.22, 0.45), absorption);
    float diffuse = 0.6 + 0.4 * max(dot(normal, lightDirection), 0.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
    float height = dot(reflect(-view, normal), upDirection) * 0.5 + 0.5;
    vec3 sky = mix(vec3(0.10, 0.14, 0.20), vec3(0.75, 0.85, 0.95), height);
    float specular = pow(max(dot(normal, normalize(lightDirection + view)), 0.0), 120.0);
    vec3 color = mix(water * diffuse, sky, fresnel) + vec3(0.7 * specular);
    float opacity = mix(0.55, 0.95, absorption);
    o_Color = vec4(color, max(opacity, fresnel));
}
