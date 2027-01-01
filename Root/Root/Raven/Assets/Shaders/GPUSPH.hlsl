// GPUSPH.comp（GLSL）と同じ計算を、DirectX 12用に書いたものです。片方を変えるときは、もう片方も変えてください。
// 変え忘れは、scripts/check-gpu-shader-pairs.pyが検出します。
//
// 製品経路の近傍探索（Linked Cell）だけを持ちます。比較用の方式（Compact）、計測用カウンター、CFLの比較用の出力はありません。
// Bufferはすべて4 byte単位のRaw Bufferです。データの並びはGPUSPH.cppのParameters、ParticleWord、TimeControlと同じです。
RWByteAddressBuffer parameters : register(u0);
RWByteAddressBuffer particles : register(u1);
RWByteAddressBuffer links : register(u2);
RWByteAddressBuffer result : register(u3);
RWByteAddressBuffer timeControl : register(u4);

// parametersの位置（byte）
#define ORIGIN 0u
#define DIMENSIONS 16u
#define KERNEL 32u
#define DYNAMICS 48u
#define GRAVITY_VISCOSITY 64u
#define BOUNDARY_MIN 80u
#define BOUNDARY_MAX 96u
#define CFL 112u

// timeControlの位置（byte）
#define REMAINING_TIME 0u
#define SELECTED_DT 4u
#define MINIMUM_DT 8u
#define SUBSTEPS 12u
#define LIMIT_REACHED 16u
#define MAX_SPEED_BITS 20u
#define MAX_ACCELERATION_BITS 24u

// particlesは粒子ごとに、位置と質量、速度の順で並びます。
#define PARTICLE_BYTES 32u
#define VELOCITY_OFFSET 16u

static const float Epsilon = 1.0e-6;

float4 ReadParameter(uint offset)
{
    return asfloat(parameters.Load4(offset));
}

uint3 GridSize()
{
    return parameters.Load3(DIMENSIONS);
}

uint ParticleCount()
{
    return parameters.Load(DIMENSIONS + 12u);
}

uint CellCount()
{
    uint3 size = GridSize();
    return size.x * size.y * size.z;
}

int ReadLink(uint index)
{
    return asint(links.Load(index * 4u));
}

float4 ReadPositionMass(uint particle)
{
    return asfloat(particles.Load4(particle * PARTICLE_BYTES));
}

float3 ReadVelocity(uint particle)
{
    return asfloat(particles.Load3(particle * PARTICLE_BYTES + VELOCITY_OFFSET));
}

// resultの先頭は状態ワードです。続いて密度、粒子ごとの力と圧力が並びます。
uint DensityAddress(uint particle)
{
    return (particle + 1u) * 4u;
}

uint DynamicsAddress(uint particle)
{
    return (1u + ParticleCount() + 4u * particle) * 4u;
}

void ReportError(uint bit)
{
    uint previous;
    result.InterlockedOr(0u, bit, previous);
}

bool Inside(int3 cell)
{
    return all(cell >= int3(0, 0, 0)) && all(cell < int3(GridSize()));
}

bool TryCell(float3 position, out int3 cell)
{
    cell = int3(0, 0, 0);
    float3 absoluteCell = floor(position * ReadParameter(KERNEL).x);
    if (!all(abs(absoluteCell) <= float3(1000000.0, 1000000.0, 1000000.0)))
    {
        return false;
    }
    cell = int3(absoluteCell) - asint(parameters.Load3(ORIGIN));
    return Inside(cell);
}

uint CellIndex(int3 cell)
{
    uint3 size = GridSize();
    return uint(cell.x) + size.x * (uint(cell.y) + size.y * uint(cell.z));
}

float EvaluatePressure(float density)
{
    float4 dynamics = ReadParameter(DYNAMICS);
    return dynamics.y * (density - dynamics.x);
}

void ResolveBoundary(inout float position, inout float velocity, float low, float high, float restitution)
{
    if (position < low)
    {
        position = low;
        if (velocity < 0.0)
        {
            velocity = -velocity * restitution;
        }
    }
    else if (position > high)
    {
        position = high;
        if (velocity > 0.0)
        {
            velocity = -velocity * restitution;
        }
    }
}

#if defined(RAVEN_SPH_CFL_REDUCE)
// 2乗が単精度の範囲を超える場合の長さです。HLSLには倍精度の平方根がなく、倍精度の除算も任意の機能のため、
// 単精度の近似値を倍精度の乗算と加算だけで補正します。途中の値を範囲に収めるため、先に2の累乗で縮めます。
static const double LengthScale = 8.271806125530277e-25L; // 2^-80
static const double MassScale = 9.094947017729282e-13L;   // 2^-40

double ScaledLength(float3 value)
{
    double x = double(value.x) * LengthScale;
    double y = double(value.y) * LengthScale;
    double z = double(value.z) * LengthScale;
    double squared = x * x + y * y + z * z;
    double inverse = double(rsqrt(float(squared)));
    inverse = inverse * (1.5L - 0.5L * squared * inverse * inverse);
    return squared * inverse;
}

float NarrowToFloat(double value)
{
    // 範囲外の変換結果は実装ごとに違うため、無限大を明示します。valueは2の150乗より小さいので、2の-80乗倍なら必ず変換できます。
    // 倍精度のまま比べないでください。Windows Server 2022のWARPでは、倍精度の比較命令でDeviceが失われます。
    float scaled = float(value * LengthScale);
    return scaled > 281474959933440.0 ? asfloat(0x7f800000u) : float(value); // 単精度の最大値 * 2^-80
}

float WideLength(float3 value)
{
    if (any(isinf(value)))
    {
        return asfloat(0x7f800000u);
    }
    return NarrowToFloat(ScaledLength(value) * 1.2089258196146292e24L); // 2^80
}

float WideLengthOverMass(float3 value, float mass)
{
    if (any(isinf(value)))
    {
        return asfloat(0x7f800000u);
    }
    double scaledMass = double(mass) * MassScale;
    double inverse = double(1.0 / float(scaledMass));
    inverse = inverse * (2.0L - scaledMass * inverse);
    return NarrowToFloat(ScaledLength(value) * inverse * 1.099511627776e12L); // 2^(80 - 40)
}

float2 ComputeCFLMotion(uint particle)
{
    float2 motion = float2(0.0, 0.0);
    if (particle < ParticleCount())
    {
        float3 velocity = ReadVelocity(particle);
        float mass = max(0.0, ReadPositionMass(particle).w);
        float speedSquared = dot(velocity, velocity);
        if (isinf(speedSquared))
        {
            motion.x = WideLength(velocity);
        }
        else
        {
            motion.x = sqrt(speedSquared);
        }
        if (mass > Epsilon)
        {
            float3 force = asfloat(result.Load3(DynamicsAddress(particle)));
            float forceSquared = dot(force, force);
            if (isinf(forceSquared))
            {
                motion.y = WideLengthOverMass(force, mass);
            }
            else
            {
                motion.y = sqrt(forceSquared) / mass;
            }
        }
        if (any(isnan(motion)))
        {
            ReportError(16u);
            motion = float2(0.0, 0.0);
        }
    }
    return motion;
}

groupshared float2 motionMaxima[64];

void ReduceMotion(uint particle, uint lane)
{
    // GLSLは残り時間がなければ途中で戻ります。HLSLはUAVの値による分岐の中で同期できないため、0を集約して同じ結果にします。
    bool isActive = asfloat(timeControl.Load(REMAINING_TIME)) > Epsilon;
    float2 motion = float2(0.0, 0.0);
    if (isActive)
    {
        motion = ComputeCFLMotion(particle);
    }
    motionMaxima[lane] = motion;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 32u; stride > 0u; stride >>= 1u)
    {
        if (lane < stride)
        {
            motionMaxima[lane] = max(motionMaxima[lane], motionMaxima[lane + stride]);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0u && isActive)
    {
        // 非負のfloatはビット表現の大小と一致するため、グループごとに1回ずつ集約できます。
        uint previous;
        timeControl.InterlockedMax(MAX_SPEED_BITS, asuint(motionMaxima[0].x), previous);
        timeControl.InterlockedMax(MAX_ACCELERATION_BITS, asuint(motionMaxima[0].y), previous);
    }
}
#endif

#if defined(RAVEN_SPH_CFL_CHOOSE)
void ChooseTimeStep()
{
    timeControl.Store(SELECTED_DT, asuint(0.0));
    float remainingTime = asfloat(timeControl.Load(REMAINING_TIME));
    if (remainingTime <= Epsilon)
    {
        return;
    }
    float4 cfl = ReadParameter(CFL);
    float smoothingRadius = ReadParameter(KERNEL).w;
    uint substeps = timeControl.Load(SUBSTEPS);
    float stableDt = remainingTime;
    float speed = max(asfloat(timeControl.Load(MAX_SPEED_BITS)), cfl.w);
    float acceleration = asfloat(timeControl.Load(MAX_ACCELERATION_BITS));
    timeControl.Store2(MAX_SPEED_BITS, uint2(0u, 0u));
    if (cfl.x > 0.0 && speed > Epsilon)
    {
        stableDt = min(stableDt, cfl.x * smoothingRadius / speed);
    }
    if (cfl.y > 0.0 && acceleration > Epsilon)
    {
        stableDt = min(stableDt, cfl.y * sqrt(smoothingRadius / acceleration));
    }
    stableDt = min(max(stableDt, cfl.z), remainingTime);
    if (substeps + 1u == parameters.Load(ORIGIN + 12u) && stableDt + Epsilon < remainingTime)
    {
        timeControl.Store(LIMIT_REACHED, 1u);
        stableDt = remainingTime;
    }
    if (!(stableDt > 0.0))
    {
        timeControl.Store(REMAINING_TIME, asuint(0.0));
        return;
    }
    float minimumDt = stableDt;
    if (substeps != 0u)
    {
        minimumDt = min(asfloat(timeControl.Load(MINIMUM_DT)), stableDt);
    }
    timeControl.Store4(REMAINING_TIME, uint4(asuint(remainingTime - stableDt), asuint(stableDt), asuint(minimumDt), substeps + 1u));
}
#endif

#if defined(RAVEN_SPH_INTEGRATE)
void Integrate(uint particle)
{
    float4 positionMass = ReadPositionMass(particle);
    float3 position = positionMass.xyz;
    float3 velocity = ReadVelocity(particle);
    float mass = max(0.0, positionMass.w);
    float3 force = asfloat(result.Load3(DynamicsAddress(particle)));
#ifdef RAVEN_SPH_ADAPTIVE
    float dt = asfloat(timeControl.Load(SELECTED_DT));
#else
    float dt = ReadParameter(DYNAMICS).z;
#endif
    if (mass > Epsilon)
    {
        velocity += (force / mass) * dt;
        position += velocity * dt;
    }
    float4 low = ReadParameter(BOUNDARY_MIN);
    float4 high = ReadParameter(BOUNDARY_MAX);
    if (low.w > 0.0)
    {
        ResolveBoundary(position.x, velocity.x, low.x, high.x, high.w);
        ResolveBoundary(position.y, velocity.y, low.y, high.y, high.w);
        ResolveBoundary(position.z, velocity.z, low.z, high.z, high.w);
    }
    int3 nextCell;
    bool isInside = TryCell(position, nextCell);
    if (isInside == false || any(isnan(velocity)) || any(isinf(velocity)))
    {
        ReportError(4u);
        return;
    }
    particles.Store3(particle * PARTICLE_BYTES, asuint(position));
    particles.Store3(particle * PARTICLE_BYTES + VELOCITY_OFFSET, asuint(velocity));
}
#endif

#if defined(RAVEN_SPH_BUILD)
void Build(uint particle, int3 center)
{
    // セル内には粒子ごとのリンクを使い、局所的な密集でも固定バケット容量を超えません。
    uint previous;
    links.InterlockedExchange(CellIndex(center) * 4u, particle, previous);
    links.Store((CellCount() + particle) * 4u, previous);
}
#endif

#if defined(RAVEN_SPH_DENSITY)
void ComputeDensity(uint particle, float3 position, int3 center)
{
    float4 kernelParams = ReadParameter(KERNEL);
    uint cellCount = CellCount();
    float density = 0.0;
    // セル幅は2hなので、隣接する27セルの外にはh以内の粒子はありません。
    for (int z = -1; z <= 1; ++z)
    {
        for (int y = -1; y <= 1; ++y)
        {
            for (int x = -1; x <= 1; ++x)
            {
                int3 cell = center + int3(x, y, z);
                if (Inside(cell) == false)
                {
                    continue;
                }
                for (int neighbor = ReadLink(CellIndex(cell)); neighbor >= 0; neighbor = ReadLink(cellCount + uint(neighbor)))
                {
                    float4 other = ReadPositionMass(uint(neighbor));
                    float3 displacement = position - other.xyz;
                    float rSquared = dot(displacement, displacement);
                    if (rSquared <= kernelParams.y)
                    {
                        float gap = kernelParams.y - rSquared;
                        density += max(0.0, other.w) * (kernelParams.z * gap * gap * gap);
                    }
                }
            }
        }
    }
    if (isnan(density) || isinf(density))
    {
        ReportError(2u);
    }
    result.Store(DensityAddress(particle), asuint(density));
}
#endif

#if defined(RAVEN_SPH_FORCE)
void ComputeForce(uint particle, float3 position, int3 center)
{
    float4 kernelParams = ReadParameter(KERNEL);
    float spiky = ReadParameter(DYNAMICS).w;
    float4 gravityViscosity = ReadParameter(GRAVITY_VISCOSITY);
    uint cellCount = CellCount();
    float density = asfloat(result.Load(DensityAddress(particle)));
    float pressure = EvaluatePressure(density);
    float mass = max(0.0, ReadPositionMass(particle).w);
    float3 force = gravityViscosity.xyz * mass;
    float3 velocity = ReadVelocity(particle);
    if (mass > Epsilon && density > Epsilon)
    {
        float ownPressureTerm = pressure / (density * density);
        for (int z = -1; z <= 1; ++z)
        {
            for (int y = -1; y <= 1; ++y)
            {
                for (int x = -1; x <= 1; ++x)
                {
                    int3 cell = center + int3(x, y, z);
                    if (Inside(cell) == false)
                    {
                        continue;
                    }
                    for (int neighbor = ReadLink(CellIndex(cell)); neighbor >= 0; neighbor = ReadLink(cellCount + uint(neighbor)))
                    {
                        float4 other = ReadPositionMass(uint(neighbor));
                        float3 displacement = position - other.xyz;
                        float rSquared = dot(displacement, displacement);
                        if (uint(neighbor) == particle || rSquared <= Epsilon * Epsilon || rSquared > kernelParams.y)
                        {
                            continue;
                        }
                        float neighborMass = max(0.0, other.w);
                        float neighborDensity = asfloat(result.Load(DensityAddress(uint(neighbor))));
                        if (neighborMass <= Epsilon || neighborDensity <= Epsilon)
                        {
                            continue;
                        }
                        float separation = sqrt(rSquared);
                        if (separation > kernelParams.w)
                        {
                            continue;
                        }
                        float gap = kernelParams.w - separation;
                        if (separation > Epsilon)
                        {
                            float neighborPressureTerm = EvaluatePressure(neighborDensity) / (neighborDensity * neighborDensity);
                            force += (displacement * (spiky * gap * gap / separation))
                                * (-mass * neighborMass * (ownPressureTerm + neighborPressureTerm));
                        }
                        if (gravityViscosity.w > 0.0)
                        {
                            float3 neighborVelocity = ReadVelocity(uint(neighbor));
                            // CPUと同じく、両方の密度の逆数の平均を使って対の力を相殺させる。
                            float inverseDensity = 0.5 * (1.0 / density + 1.0 / neighborDensity);
                            force += (neighborVelocity - velocity)
                                * (mass * gravityViscosity.w * neighborMass * inverseDensity * (-spiky * gap));
                        }
                    }
                }
            }
        }
    }
    if (isnan(pressure) || isinf(pressure) || any(isnan(force)) || any(isinf(force)))
    {
        ReportError(8u);
    }
    result.Store4(DynamicsAddress(particle), asuint(float4(force, pressure)));
}
#endif

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID)
{
    uint particle = id.x;
#if defined(RAVEN_SPH_CFL_BEGIN)
    if (particle == 0u)
    {
        timeControl.Store4(REMAINING_TIME, uint4(asuint(ReadParameter(DYNAMICS).z), 0u, 0u, 0u));
        timeControl.Store3(LIMIT_REACHED, uint3(0u, 0u, 0u));
    }
#elif defined(RAVEN_SPH_CFL_REDUCE)
    ReduceMotion(particle, local.x);
#elif defined(RAVEN_SPH_CFL_CHOOSE)
    if (particle == 0u)
    {
        ChooseTimeStep();
    }
#else
#ifdef RAVEN_SPH_ADAPTIVE
    if (asfloat(timeControl.Load(SELECTED_DT)) <= 0.0)
    {
        return;
    }
#endif
#if defined(RAVEN_SPH_CLEAR)
    if (particle < CellCount())
    {
        links.Store(particle * 4u, asuint(-1));
    }
#else
    if (particle >= ParticleCount())
    {
        return;
    }
#if defined(RAVEN_SPH_INTEGRATE)
    Integrate(particle);
#else
    float3 position = ReadPositionMass(particle).xyz;
    int3 center;
    if (TryCell(position, center) == false)
    {
        ReportError(1u);
        return;
    }
#if defined(RAVEN_SPH_BUILD)
    Build(particle, center);
#elif defined(RAVEN_SPH_DENSITY)
    ComputeDensity(particle, position, center);
#elif defined(RAVEN_SPH_FORCE)
    ComputeForce(particle, position, center);
#endif
#endif
#endif
#endif
}
