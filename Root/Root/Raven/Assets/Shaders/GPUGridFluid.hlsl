// GPUGridFluid.comp（GLSL）と同じ計算を、DirectX 12用に書いたものです。片方を変えるときは、もう片方も変えてください。
// 変え忘れは、scripts/check-gpu-shader-pairs.pyが検出します。
//
// Bufferはfloat4を単位とするRaw Bufferです。parametersは順に、原点と刻み、セル幅と粒子の半径、加速度、粘性の重みです。
RWByteAddressBuffer parameters : register(u0);
RWByteAddressBuffer oldVelocity : register(u1);
RWByteAddressBuffer outputValues : register(u2);
RWTexture3D<float> boundary : register(u3);

float4 ReadSetting(uint index)
{
    return asfloat(parameters.Load4(index * 16u));
}

int3 BoundarySize()
{
    uint3 size;
    boundary.GetDimensions(size.x, size.y, size.z);
    return int3(size);
}

uint CellIndex(int3 cell, int3 size)
{
    return uint(cell.x + size.x * (cell.y + size.y * cell.z));
}

float3 Center(int3 cell)
{
    return ReadSetting(0u).xyz + (float3(cell) + 0.5) * ReadSetting(1u).xyz;
}

float3 GridCoordinate(float3 p, int3 size)
{
    return clamp((p - ReadSetting(0u).xyz) / ReadSetting(1u).xyz - 0.5, float3(0.0, 0.0, 0.0), float3(size - 1));
}

float3 ReadVelocity(int3 cell, int3 size)
{
    return asfloat(oldVelocity.Load3(CellIndex(clamp(cell, int3(0, 0, 0), size - 1), size) * 16u));
}

float3 SampleVelocity(float3 p, int3 size)
{
    float3 coordinate = GridCoordinate(p, size);
    int3 a = int3(coordinate);
    float3 t = frac(coordinate);
    float3 value = float3(0.0, 0.0, 0.0);
    for (int z = 0; z < 2; ++z)
    {
        for (int y = 0; y < 2; ++y)
        {
            for (int x = 0; x < 2; ++x)
            {
                float3 w = lerp(1.0 - t, t, float3(x, y, z));
                value += ReadVelocity(a + int3(x, y, z), size) * w.x * w.y * w.z;
            }
        }
    }
    return value;
}

float SampleDistance(float3 p, int3 size)
{
    float3 coordinate = GridCoordinate(p, size);
    int3 a = int3(coordinate);
    float3 t = frac(coordinate);
    float value = 0.0;
    for (int z = 0; z < 2; ++z)
    {
        for (int y = 0; y < 2; ++y)
        {
            for (int x = 0; x < 2; ++x)
            {
                float3 w = lerp(1.0 - t, t, float3(x, y, z));
                value += boundary[uint3(min(a + int3(x, y, z), size - 1))] * w.x * w.y * w.z;
            }
        }
    }
    return value;
}

float3 DistanceGradient(float3 p, int3 size, float3 stepSize)
{
    float3 dx = float3(stepSize.x, 0.0, 0.0);
    float3 dy = float3(0.0, stepSize.y, 0.0);
    float3 dz = float3(0.0, 0.0, stepSize.z);
    return float3(SampleDistance(p + dx, size) - SampleDistance(p - dx, size),
        SampleDistance(p + dy, size) - SampleDistance(p - dy, size),
        SampleDistance(p + dz, size) - SampleDistance(p - dz, size)) / (2.0 * stepSize);
}

#ifdef RAVEN_GRID
void UpdateVelocity(uint index)
{
    int3 size = BoundarySize();
    if (index >= uint(size.x * size.y * size.z))
    {
        return;
    }
    int3 cell = int3(int(index) % size.x, (int(index) / size.x) % size.y, int(index) / (size.x * size.y));
    if (boundary[uint3(cell)] <= 0.0)
    {
        outputValues.Store4(index * 16u, uint4(0u, 0u, 0u, 0u));
        return;
    }
    float dt = ReadSetting(0u).w;
    float3 w = ReadSetting(3u).xyz;
    float3 advected = SampleVelocity(Center(cell) - dt * ReadVelocity(cell, size), size);
    float3 velocity = (1.0 - 2.0 * (w.x + w.y + w.z)) * advected + ReadSetting(2u).xyz * dt;
    velocity += (ReadVelocity(cell + int3(1, 0, 0), size) + ReadVelocity(cell - int3(1, 0, 0), size)) * w.x;
    velocity += (ReadVelocity(cell + int3(0, 1, 0), size) + ReadVelocity(cell - int3(0, 1, 0), size)) * w.y;
    velocity += (ReadVelocity(cell + int3(0, 0, 1), size) + ReadVelocity(cell - int3(0, 0, 1), size)) * w.z;
    outputValues.Store4(index * 16u, asuint(float4(velocity, 0.0)));
}
#else
void MoveParticle(uint particleIndex)
{
    // 粒子ごとに、位置と衝突回数、速度と状態の2つのfloat4が並びます。
    uint address = particleIndex * 32u;
    uint outputBytes;
    outputValues.GetDimensions(outputBytes);
    if (address >= outputBytes)
    {
        return;
    }
    int3 size = BoundarySize();
    float4 particle = asfloat(outputValues.Load4(address));
    float3 velocity = SampleVelocity(particle.xyz, size);
    float dt = ReadSetting(0u).w;
    float3 spacing = ReadSetting(1u).xyz;
    float radius = ReadSetting(1u).w;
    const int maxSteps = 32;
    float maxIncrement = 0.25 * min(spacing.x, min(spacing.y, spacing.z));
    float maxTravel = maxIncrement * float(maxSteps);
    float travel = length(velocity) * dt;
    float flags = 0.0;
    if (isnan(travel) || isinf(travel))
    {
        outputValues.Store4(address + 16u, asuint(float4(0.0, 0.0, 0.0, 1.0)));
        return;
    }
    if (travel > maxTravel)
    {
        velocity *= maxTravel / travel;
        travel = maxTravel;
        flags = 2.0;
    }
    int steps = clamp(int(ceil(travel / maxIncrement)), 1, maxSteps);
    float3 increment = velocity * dt / float(steps);
    float3 low = Center(int3(1, 1, 1));
    float3 high = Center(size - 2);
    float3 position = particle.xyz;
    // GLSLは衝突の処理を移動のループの中で行います。HLSLで同じ書き方にすると、Windows SDKのdxcの最適化とWARPの組み合わせで、
    // 高速の粒子の法線が0になり、止まってしまいます。計算は変えずに、処理をループの外へ出しています。
    float3 next = position;
    float separation = radius;
    for (int stepIndex = 0; stepIndex < steps && separation >= radius; ++stepIndex)
    {
        position = next;
        next = clamp(position + increment, low, high);
        separation = SampleDistance(next, size);
    }
    if (separation >= radius)
    {
        position = next;
    }
    else
    {
        float3 normal = DistanceGradient(next, size, spacing);
        float squared = dot(normal, normal);
        bool isCorrected = false;
        if (squared > 1.0e-8 && !isinf(squared))
        {
            normal *= rsqrt(squared);
            // 三線形距離は厳密なSDFからずれるため、補正後の位置も検査します。
            for (int projection = 0; projection < 3 && separation < radius; ++projection)
            {
                next = clamp(next + normal * (radius - separation), low, high);
                separation = SampleDistance(next, size);
            }
            isCorrected = separation + 1.0e-5 >= radius;
        }
        if (isCorrected)
        {
            position = next;
            velocity -= normal * min(dot(velocity, normal), 0.0);
            particle.w += 1.0;
        }
        else
        {
            velocity = float3(0.0, 0.0, 0.0);
            flags += 1.0;
        }
    }
    outputValues.Store4(address, asuint(float4(position, particle.w)));
    outputValues.Store4(address + 16u, asuint(float4(velocity, flags)));
}
#endif

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
#ifdef RAVEN_GRID
    UpdateVelocity(id.x);
#else
    MoveParticle(id.x);
#endif
}
