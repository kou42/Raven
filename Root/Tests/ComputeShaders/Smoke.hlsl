RWByteAddressBuffer values : register(u0);
RWTexture3D<float> volume : register(u1);
RWByteAddressBuffer scratch : register(u2);

[numthreads(8, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    const uint i = id.x;
    uint bytes;
    values.GetDimensions(bytes);
    if (i < bytes / 4)
    {
        const uint value = values.Load(4 * i) * 3 + 7;
        values.Store(4 * i, value);
        scratch.Store(4 * i, value);
    }
    if (i < 8)
        volume[uint3(i & 1, (i >> 1) & 1, i >> 2)] = float(i) / 8.0;
}

struct VertexOutput
{
    float4 position : SV_Position;
    nointerpolation uint instance : TEXCOORD0;
};

VertexOutput VSMain(uint id : SV_VertexID, uint instance : SV_InstanceID)
{
    const float2 vertices[3] = {float2(-1, -1), float2(3, -1), float2(-1, 3)};
    VertexOutput output;
    output.position = float4(vertices[id], 0, 1);
    output.instance = instance;
    return output;
}

Texture3D<float> sampled : register(t0);
SamplerState volumeSampler : register(s0);

float4 PSMain(VertexOutput input) : SV_Target
{
    if (uint(input.position.y) != input.instance) { discard; }
    const int i = int(input.position.x);
    const float3 uvw = (float3(i & 1, (i >> 1) & 1, i >> 2) + 0.5) / 2.0;
    return float4(sampled.SampleLevel(volumeSampler, uvw, 0), 1, 0, 1);
}
