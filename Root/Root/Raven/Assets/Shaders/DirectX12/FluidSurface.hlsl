// 粒子を水面として描くShaderです。各段階の内容はFragment/FluidSurface*.fragと同じです。
// u_PassConstants[0] : Projectionの(0,0)、(1,1)、(2,2)、(2,3)。左右上下が対称な透視投影だけを扱う。
// u_PassConstants[1] : 粒子の半径、奥行きの差の上限
// u_PassConstants[2] : 視点座標での光源の向き
// u_PassConstants[3] : 視点座標での空の向き
cbuffer PassConstants : register(b0)
{
    float4 u_PassConstants[5];
};
// 平滑化は0だけを読む。合成では0が平滑化した奥行き、1が厚み。
Texture2D<float> u_Texture0 : register(t0);
Texture2D<float> u_Texture1 : register(t1);
SamplerState u_Sampler : register(s0);

struct ParticleInput
{
    float3 Center : POSITION;
    // 中心から見た角の向き。上が正で、各成分は-1か1。
    float2 Corner : TEXCOORD;
};

struct ParticleOutput
{
    float4 Position : SV_POSITION;
    float3 Center : TEXCOORD0;
    float2 Offset : TEXCOORD1;
};

struct ScreenOutput
{
    float4 Position : SV_POSITION;
    // 左上が原点。
    float2 Texcoord : TEXCOORD0;
};

struct DepthOutput
{
    float ViewDepth : SV_TARGET;
    float Depth : SV_DEPTH;
};

struct CompositeOutput
{
    float4 Color : SV_TARGET;
    float Depth : SV_DEPTH;
};

// 視点からの奥行きを、0から1の深度へ変換する。
float ToDeviceDepth(float viewDepth)
{
    return (-u_PassConstants[0].z * viewDepth + u_PassConstants[0].w) / viewDepth * 0.5 + 0.5;
}

ParticleOutput ParticleVS(ParticleInput input)
{
    float3 position = input.Center + float3(input.Corner * u_PassConstants[1].x, 0.0);
    float4 projection = u_PassConstants[0];
    float4 clip = float4(projection.xy * position.xy, projection.z * position.z + projection.w, -position.z);
    ParticleOutput output;
    // DirectX 12は深度の範囲が0から1。
    output.Position = float4(clip.xy, 0.5 * (clip.z + clip.w), clip.w);
    output.Center = input.Center;
    output.Offset = input.Corner;
    return output;
}

ScreenOutput ScreenVS(uint vertexID : SV_VertexID)
{
    ScreenOutput output;
    output.Texcoord = float2((vertexID << 1) & 2, vertexID & 2);
    output.Position = float4(output.Texcoord.x * 2.0 - 1.0, 1.0 - output.Texcoord.y * 2.0, 0.0, 1.0);
    return output;
}

DepthOutput DepthPS(ParticleOutput input)
{
    float radiusSquared = dot(input.Offset, input.Offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    DepthOutput output;
    output.ViewDepth = -(input.Center.z + sqrt(max(1.0 - radiusSquared, 0.0)) * u_PassConstants[1].x);
    output.Depth = ToDeviceDepth(output.ViewDepth);
    return output;
}

float ThicknessPS(ParticleOutput input) : SV_TARGET
{
    float radiusSquared = dot(input.Offset, input.Offset);
    if (radiusSquared > 1.0)
    {
        discard;
    }
    return 2.0 * u_PassConstants[1].x * sqrt(max(1.0 - radiusSquared, 0.0));
}

int2 GetTextureSize()
{
    uint width;
    uint height;
    u_Texture0.GetDimensions(width, height);
    return int2(width, height);
}

float FetchNeighbor(int2 pixel, int2 size, float center)
{
    float depth = u_Texture0.Load(int3(clamp(pixel, int2(0, 0), size - 1), 0));
    // 奥行きが上限より離れた隣は、別の水面として扱う。
    // 輪郭の外側では傾きを0とし、手前と奥の水面が混ざらないようにする。
    return (depth <= 0.0 || abs(depth - center) > u_PassConstants[1].y) ? center : depth;
}

// 曲率流による奥行きの平滑化。画像の上下が逆でも、上下方向の傾きは符号だけが変わり、結果は同じになる。
// W. J. van der Laan, S. Green, M. Sainz,
// "Screen Space Fluid Rendering with Curvature Flow", I3D 2009.
float SmoothPS(ScreenOutput input) : SV_TARGET
{
    // 平らな面での1回の拡散量。0.25を超えると計算が不安定になる。
    const float diffusion = 0.2;
    int2 size = GetTextureSize();
    int2 pixel = int2(input.Position.xy);
    float z = u_Texture0.Load(int3(pixel, 0));
    if (z <= 0.0)
    {
        return 0.0;
    }

    float left = FetchNeighbor(pixel + int2(-1, 0), size, z);
    float right = FetchNeighbor(pixel + int2(1, 0), size, z);
    float down = FetchNeighbor(pixel + int2(0, -1), size, z);
    float up = FetchNeighbor(pixel + int2(0, 1), size, z);
    float zx = 0.5 * (right - left);
    float zy = 0.5 * (up - down);
    float zxx = right - 2.0 * z + left;
    float zyy = up - 2.0 * z + down;
    float zxy = 0.25 * (FetchNeighbor(pixel + int2(1, 1), size, z) - FetchNeighbor(pixel + int2(-1, 1), size, z)
        - FetchNeighbor(pixel + int2(1, -1), size, z) + FetchNeighbor(pixel + int2(-1, -1), size, z));

    float2 c = 2.0 / (float2(size) * u_PassConstants[0].xy);
    float2 cc = c * c;
    float d = cc.y * zx * zx + cc.x * zy * zy + cc.x * cc.y * z * z;
    float dx = 2.0 * (cc.y * zx * zxx + cc.x * zy * zxy + cc.x * cc.y * z * zx);
    float dy = 2.0 * (cc.y * zx * zxy + cc.x * zy * zyy + cc.x * cc.y * z * zy);
    float ex = 0.5 * zx * dx - zxx * d;
    float ey = 0.5 * zy * dy - zyy * d;
    float curvature = (c.y * ex + c.x * ey) / pow(d, 1.5);

    // 解像度と距離が変わっても拡散の幅が画素単位でそろうよう、平らな面での係数を打ち消す。
    return z - diffusion * 0.5 * (c.x + c.y) * z * curvature;
}

// 水のある画素だけを使って補間する。水がないときは0を返す。
float SampleDepth(float2 texcoord, int2 size)
{
    float2 position = texcoord * float2(size) - 0.5;
    int2 base = int2(floor(position));
    float2 blend = frac(position);
    float depths[4];
    float weights[4];
    float coverage = 0.0;
    float reference = 0.0;
    float largest = 0.0;
    [unroll]
    for (int index = 0; index < 4; ++index)
    {
        int2 offset = int2(index & 1, index >> 1);
        depths[index] = u_Texture0.Load(int3(clamp(base + offset, int2(0, 0), size - 1), 0));
        float2 weight = lerp(1.0 - blend, blend, float2(offset));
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
    [unroll]
    for (int sampleIndex = 0; sampleIndex < 4; ++sampleIndex)
    {
        if (weights[sampleIndex] > 0.0 && abs(depths[sampleIndex] - reference) <= u_PassConstants[1].y)
        {
            sum += depths[sampleIndex] * weights[sampleIndex];
            total += weights[sampleIndex];
        }
    }
    return sum / total;
}

float3 GetPosition(float2 texcoord, float depth)
{
    float2 device = float2(texcoord.x * 2.0 - 1.0, 1.0 - texcoord.y * 2.0);
    return float3(device / u_PassConstants[0].xy * depth, -depth);
}

// 輪郭をまたがない側の隣を使い、水面に沿った方向を求める。
float3 GetTangent(float2 texcoord, int2 size, float2 offset, float3 center, float depth)
{
    float before = SampleDepth(texcoord - offset, size);
    float after = SampleDepth(texcoord + offset, size);
    bool hasBefore = before > 0.0 && abs(before - depth) <= u_PassConstants[1].y;
    bool hasAfter = after > 0.0 && abs(after - depth) <= u_PassConstants[1].y;
    if (hasAfter && (hasBefore == false || abs(after - depth) <= abs(before - depth)))
    {
        return GetPosition(texcoord + offset, after) - center;
    }
    if (hasBefore)
    {
        return center - GetPosition(texcoord - offset, before);
    }
    return GetPosition(texcoord + offset, depth) - center;
}

CompositeOutput CompositePS(ScreenOutput input)
{
    float3 lightDirection = u_PassConstants[2].xyz;
    float3 upDirection = u_PassConstants[3].xyz;
    int2 size = GetTextureSize();
    float depth = SampleDepth(input.Texcoord, size);
    if (depth <= 0.0)
    {
        discard;
    }
    float3 position = GetPosition(input.Texcoord, depth);
    float2 texel = 1.0 / float2(size);
    float3 tangent = GetTangent(input.Texcoord, size, float2(texel.x, 0.0), position, depth);
    // 画像の行は下向きに進むため、視点座標の上へ向く差分にする。
    float3 bitangent = GetTangent(input.Texcoord, size, float2(0.0, -texel.y), position, depth);
    float3 normal = normalize(cross(tangent, bitangent));
    float3 view = normalize(-position);

    CompositeOutput output;
    // 通常の深度テストで手前の物体に隠れるよう、水面の深度を書き込む。
    output.Depth = ToDeviceDepth(depth);

    float thickness = u_Texture1.SampleLevel(u_Sampler, input.Texcoord, 0.0);
    float absorption = 1.0 - exp(-0.8 * thickness);
    float3 water = lerp(float3(0.30, 0.66, 0.78), float3(0.03, 0.22, 0.45), absorption);
    float diffuse = 0.6 + 0.4 * max(dot(normal, lightDirection), 0.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(normal, view), 0.0), 5.0);
    float height = dot(reflect(-view, normal), upDirection) * 0.5 + 0.5;
    float3 sky = lerp(float3(0.10, 0.14, 0.20), float3(0.75, 0.85, 0.95), height);
    float specular = pow(max(dot(normal, normalize(lightDirection + view)), 0.0), 120.0);
    float3 color = lerp(water * diffuse, sky, fresnel) + 0.7 * specular;
    float opacity = lerp(0.55, 0.95, absorption);
    output.Color = float4(color, max(opacity, fresnel));
    return output;
}
