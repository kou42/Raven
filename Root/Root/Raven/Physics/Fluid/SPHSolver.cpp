#include "Raven/Physics/Fluid/SPHSolver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

#if defined(_MSC_VER) && defined(_M_X64)
#include <immintrin.h>
#include <intrin.h>
#endif

#if RAVEN_PHYSICS_ENABLE_JOBS
#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"
#endif
#include "Raven/Physics/Solver/PhysicsMeasurement.h"
#include "Raven/Math/Math.h"

namespace Raven
{
namespace ph
{
namespace
{
constexpr std::size_t SimdWidth = 8u;

#if RAVEN_PHYSICS_ENABLE_JOBS
// 各区間は独立した書き込み先を持つ。受付前の失敗だけを既存経路へ戻す。
bool RunRangeGraph(JobSystem& jobs, std::size_t count, const std::function<void(std::size_t)>& compute)
{
    JobGraphBuilder builder;
    for (std::size_t index = 0; index < count; ++index)
    {
        if (builder.AddJob("SPH range", [&, index] { compute(index); }).HasValue() == false)
        {
            return false;
        }
    }
    auto graph = std::move(builder).Compile();
    if (graph.HasValue() == false)
    {
        return false;
    }
    auto run = JobGraphExecutor(jobs).Execute(std::move(graph.GetValue()));
    if (run.HasValue() == false)
    {
        return false;
    }
    // 借用中の粒子や近傍情報が残らないよう、実行例外も全区間の終端後に伝える。
    if (run.GetValue().RethrowIfFailed().HasValue() == false)
    {
        throw std::logic_error("SPH graph wait failed");
    }
    return true;
}

#endif

bool SupportsAVX2()
{
#if defined(_MSC_VER) && defined(_M_X64)
    static const bool supported = []()
    {
        int registers[4]{};
        __cpuid(registers, 0);
        if (registers[0] < 7)
        {
            return false;
        }
        __cpuid(registers, 1);
        constexpr int avxAndOsXsave = (1 << 28) | (1 << 27);
        if ((registers[2] & avxAndOsXsave) != avxAndOsXsave || (_xgetbv(0) & 6u) != 6u)
        {
            return false;
        }
        __cpuidex(registers, 7, 0);
        return (registers[1] & (1 << 5)) != 0;
    }();
    return supported;
#else
    return false;
#endif
}

struct NeighborBatch
{
    std::array<float, SimdWidth> m_Dx;
    std::array<float, SimdWidth> m_Dy;
    std::array<float, SimdWidth> m_Dz;
    std::array<float, SimdWidth> m_DistanceSquared;
};

#if defined(_MSC_VER) && defined(_M_X64)
// 明示intrinsicの発行をこの関数に限定します。通常コードに /arch:AVX2 を設定しません。
#pragma warning(push)
#pragma warning(disable: 4752)
__declspec(noinline) void EvaluateNeighborBatch(const std::array<std::vector<float>, 3>& positions,
    const std::array<uint32_t, SimdWidth>& slots, const math::Vec3& center, NeighborBatch& output,
    const float* pMass = nullptr, float hSquared = 0.0f, float poly6 = 0.0f, float* pDensity = nullptr)
{
    const __m256i indices = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(slots.data()));
    const __m256 dx = _mm256_sub_ps(_mm256_set1_ps(center.x), _mm256_i32gather_ps(positions[0].data(), indices, 4));
    const __m256 dy = _mm256_sub_ps(_mm256_set1_ps(center.y), _mm256_i32gather_ps(positions[1].data(), indices, 4));
    const __m256 dz = _mm256_sub_ps(_mm256_set1_ps(center.z), _mm256_i32gather_ps(positions[2].data(), indices, 4));
    const __m256 xy = _mm256_add_ps(_mm256_mul_ps(dx, dx), _mm256_mul_ps(dy, dy));
    const __m256 squared = _mm256_add_ps(xy, _mm256_mul_ps(dz, dz));
    _mm256_storeu_ps(output.m_DistanceSquared.data(), squared);
    if (pDensity != nullptr)
    {
        const __m256 gap = _mm256_sub_ps(_mm256_set1_ps(hSquared), squared);
        const __m256 mass = _mm256_max_ps(_mm256_i32gather_ps(pMass, indices, 4), _mm256_setzero_ps());
        const __m256 first = _mm256_mul_ps(_mm256_set1_ps(poly6), gap);
        const __m256 kernel = _mm256_mul_ps(_mm256_mul_ps(first, gap), gap);
        _mm256_storeu_ps(pDensity, _mm256_mul_ps(mass, kernel));
    }
    else
    {
        _mm256_storeu_ps(output.m_Dx.data(), dx);
        _mm256_storeu_ps(output.m_Dy.data(), dy);
        _mm256_storeu_ps(output.m_Dz.data(), dz);
    }
}
#pragma warning(pop)
#endif

constexpr float MinimumSmoothingRadius = 1.0e-4f;
constexpr float MinimumSpatialHashCellSizeScale = 0.01f;
constexpr std::size_t InitialNeighborCapacity = 1024u;
// 512粒子では投入コストが勝つため、1,024粒子から、1範囲を256粒子まで小さくできるようにします。
constexpr std::size_t MinimumParticlesForForceJobs = 1024u;
constexpr std::size_t MinimumParticlesPerForceRange = 256u;
constexpr std::size_t MinimumParticlesForWeightedForceRanges = 2048u;
constexpr std::size_t MinimumParticlesPerWeightedForceRange = 128u;
constexpr uint64_t ForceParticleWork = 16u;
constexpr uint64_t ForceAcceptedNeighborWork = 4u;
constexpr double ForceWorkSkewRatio = 1.5;
constexpr std::size_t MinimumParticlesPerDensityRange = 512u;

using Clock = std::chrono::steady_clock;

void RecordSPHCounter(const char* name, double value)
{
    measurement::AddCpuCounter(name, value);
    measurement::RecordCounter(name, value, measurement::Category::Physics);
}

void ResolveBoundaryAxis(float& position, float& velocity, float minimum, float maximum, float restitution)
{
    if (position < minimum)
    {
        position = minimum;
        if (velocity < 0.0f)
        {
            velocity = -velocity * restitution;
        }
        return;
    }

    if (position > maximum)
    {
        position = maximum;
        if (velocity > 0.0f)
        {
            velocity = -velocity * restitution;
        }
    }
}

double LengthSquaredForStatistics(const math::Vec3& value)
{
    const float squared = value.LengthSq();
    if (std::isfinite(squared) && squared >= std::numeric_limits<float>::min())
    {
        return squared;
    }

    // 通常値では従来のfloatの積和を使い、float二乗の範囲外だけdoubleへ広げます。
    const double x = value.x;
    const double y = value.y;
    const double z = value.z;
    return x * x + y * y + z * z;
}

float NarrowMagnitude(double value)
{
    return value > std::numeric_limits<float>::max()
        ? std::numeric_limits<float>::infinity()
        : static_cast<float>(value);
}

struct BoundaryBounds
{
    math::Vec3 m_Minimum;
    math::Vec3 m_Maximum;
};

BoundaryBounds ComputeBoundaryBounds(const SPHSettings& settings)
{
    const float radius = settings.BoundaryParticleRadius;
    BoundaryBounds bounds{settings.BoundaryMinimum + math::Vec3(radius),
        settings.BoundaryMaximum - math::Vec3(radius)};
    const auto collapseInvertedAxis = [](float& minimum, float& maximum, float lower, float upper)
    {
        if (minimum > maximum)
        {
            const float center = (lower + upper) * 0.5f;
            minimum = center;
            maximum = center;
        }
    };
    collapseInvertedAxis(bounds.m_Minimum.x, bounds.m_Maximum.x,
        settings.BoundaryMinimum.x, settings.BoundaryMaximum.x);
    collapseInvertedAxis(bounds.m_Minimum.y, bounds.m_Maximum.y,
        settings.BoundaryMinimum.y, settings.BoundaryMaximum.y);
    collapseInvertedAxis(bounds.m_Minimum.z, bounds.m_Maximum.z,
        settings.BoundaryMinimum.z, settings.BoundaryMaximum.z);
    return bounds;
}

void ResolveParticleBoundary(FluidParticle& particle, const BoundaryBounds& bounds, float restitution)
{
    ResolveBoundaryAxis(particle.Position.x, particle.Velocity.x, bounds.m_Minimum.x, bounds.m_Maximum.x, restitution);
    ResolveBoundaryAxis(particle.Position.y, particle.Velocity.y, bounds.m_Minimum.y, bounds.m_Maximum.y, restitution);
    ResolveBoundaryAxis(particle.Position.z, particle.Velocity.z, bounds.m_Minimum.z, bounds.m_Maximum.z, restitution);
}

void IntegrateParticle(FluidParticle& particle, float mass, float deltaTime)
{
    if (mass > math::Epsilon)
    {
        const math::Vec3 acceleration = particle.Force / mass;
        particle.Velocity += acceleration * deltaTime;
        particle.Position += particle.Velocity * deltaTime;
    }
}

}

SPHSolver::SPHSolver(const SPHSettings& settings, ParticleLayout layout)
    : m_ParticleLayout(layout)
    , m_SpatialHash(settings.SmoothingRadius)
{
    SetSettings(settings);
}

void SPHSolver::ParticleSoA::Build(const std::vector<FluidParticle>& particles, float cellSize, ParticleLayout layout)
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.SoAConversion", measurement::Category::Physics);
    const bool isSorted = layout != ParticleLayout::SoA;
    m_UsesAVX2 = layout == ParticleLayout::CellSortedAVX2
        && particles.size() <= static_cast<std::size_t>(std::numeric_limits<int32_t>::max()) && SupportsAVX2();
    m_IndexToSlot.resize(particles.size());
    m_Mass.resize(particles.size());
    for (std::size_t axis = 0u; axis < m_Position.size(); ++axis)
    {
        m_Position[axis].resize(particles.size());
        m_Velocity[axis].resize(particles.size());
    }
    if (isSorted == true)
    {
        measurement::ProfiledTraceScope sortTrace("Physics.Fluid.SPH.SoACellSort", measurement::Category::Physics);
        m_CellOrder.resize(particles.size());
        const float inverseCellSize = 1.0f / cellSize;
        const auto cellOf = [inverseCellSize](float value)
        {
            return std::isfinite(value) ? std::floor(value * inverseCellSize) : 0.0f;
        };
        for (std::size_t index = 0u; index < particles.size(); ++index)
        {
            const auto position = particles[index].Position;
            m_CellOrder[index] = {{cellOf(position.x), cellOf(position.y), cellOf(position.z)},
                static_cast<uint32_t>(index)};
        }
        std::sort(m_CellOrder.begin(), m_CellOrder.end(), [](const CellEntry& lhs, const CellEntry& rhs)
        {
            return std::tie(lhs.m_Cell.z, lhs.m_Cell.y, lhs.m_Cell.x, lhs.m_Index)
                < std::tie(rhs.m_Cell.z, rhs.m_Cell.y, rhs.m_Cell.x, rhs.m_Index);
        });
    }
    for (std::size_t slot = 0u; slot < particles.size(); ++slot)
    {
        const auto index = isSorted ? m_CellOrder[slot].m_Index : slot;
        const auto& particle = particles[index];
        m_IndexToSlot[index] = static_cast<uint32_t>(slot);
        m_Position[0][slot] = particle.Position.x;
        m_Position[1][slot] = particle.Position.y;
        m_Position[2][slot] = particle.Position.z;
        m_Velocity[0][slot] = particle.Velocity.x;
        m_Velocity[1][slot] = particle.Velocity.y;
        m_Velocity[2][slot] = particle.Velocity.z;
        m_Mass[slot] = particle.Mass;
    }
}

math::Vec3 SPHSolver::ParticleSoA::GetPosition(uint32_t index) const
{
    const auto slot = m_IndexToSlot[index];
    return {m_Position[0][slot], m_Position[1][slot], m_Position[2][slot]};
}

math::Vec3 SPHSolver::ParticleSoA::GetVelocity(uint32_t index) const
{
    const auto slot = m_IndexToSlot[index];
    return {m_Velocity[0][slot], m_Velocity[1][slot], m_Velocity[2][slot]};
}

std::size_t SPHSolver::ParticleSoA::GetCapacityBytes() const
{
    std::size_t bytes = m_Mass.capacity() * sizeof(float) + m_IndexToSlot.capacity() * sizeof(uint32_t)
        + m_CellOrder.capacity() * sizeof(CellEntry);
    for (std::size_t axis = 0u; axis < m_Position.size(); ++axis)
    {
        bytes += (m_Position[axis].capacity() + m_Velocity[axis].capacity()) * sizeof(float);
    }
    return bytes;
}

void SPHSolver::SetExecutionBackend(ExecutionBackend backend)
{
    m_ExecutionBackend = backend;
}

void SPHSolver::SetSettings(const SPHSettings& settings)
{
    if (settings.MaximumCachedNeighbors < m_Settings.MaximumCachedNeighbors)
    {
        // 設定を下げた後も旧予算のバッファを保持し続けないようにします。
        for (DensityJobBuffer& buffer : m_DensityBuffers)
        {
            buffer = {};
        }
    }
    m_Settings = settings;
    m_Settings.SmoothingRadius = std::max(settings.SmoothingRadius, MinimumSmoothingRadius);
    m_Kernel = SPHKernel(m_Settings.SmoothingRadius);
    m_Settings.SpatialHashCellSizeScale = std::max(
        settings.SpatialHashCellSizeScale,
        MinimumSpatialHashCellSizeScale);
    m_Settings.VerletSkinScale = std::isfinite(settings.VerletSkinScale)
        ? std::clamp(settings.VerletSkinScale, 0.0f, 1.0f)
        : 0.0f;
    if (m_Settings.VerletSkinScale == 0.0f || m_Settings.MaximumCachedNeighbors == 0u)
    {
        std::vector<math::Vec3>().swap(m_VerletReferencePositions);
    }
    m_Settings.RestDensity = std::max(0.0f, settings.RestDensity);
    m_Settings.PressureStiffness = std::max(0.0f, settings.PressureStiffness);
    m_Settings.Viscosity = std::max(0.0f, settings.Viscosity);
    m_Settings.CFLFactor = std::max(0.0f, settings.CFLFactor);
    m_Settings.SpeedOfSoundScale = std::max(0.0f, settings.SpeedOfSoundScale);
    m_Settings.AccelerationTimeStepFactor = std::max(0.0f, settings.AccelerationTimeStepFactor);
    m_Settings.MinimumTimeStep = std::max(0.0f, settings.MinimumTimeStep);
    m_Settings.MaximumSubsteps = std::max(1u, settings.MaximumSubsteps);
    m_Settings.BoundaryParticleRadius = std::max(0.0f, settings.BoundaryParticleRadius);
    m_Settings.BoundaryRestitution = std::clamp(settings.BoundaryRestitution, 0.0f, 1.0f);
    m_Settings.BoundaryMinimum = {
        std::min(settings.BoundaryMinimum.x, settings.BoundaryMaximum.x),
        std::min(settings.BoundaryMinimum.y, settings.BoundaryMaximum.y),
        std::min(settings.BoundaryMinimum.z, settings.BoundaryMaximum.z) };
    m_Settings.BoundaryMaximum = {
        std::max(settings.BoundaryMinimum.x, settings.BoundaryMaximum.x),
        std::max(settings.BoundaryMinimum.y, settings.BoundaryMaximum.y),
        std::max(settings.BoundaryMinimum.z, settings.BoundaryMaximum.z) };

    // Kernel support radius hとSpatial Hash CellSizeは役割が異なります。
    // hはDensity / Forceの物理結果を決め、CellSizeは候補探索の効率だけを決めます。
    // Neighbor Queryはhから走査Cell数を求めるため、CellSizeを変更してもh内のParticleを取りこぼしません。
    const float spatialHashCellSize =
        m_Settings.SmoothingRadius * m_Settings.SpatialHashCellSizeScale;
    m_SpatialHash.SetCellSize(spatialHashCellSize);
}

void SPHSolver::ComputeDensity(std::vector<FluidParticle>& particles)
{
    ComputeDensity(particles, false, nullptr);
}

std::span<const SPHSolver::DensityJobBuffer> SPHSolver::ComputeDensity(
    std::vector<FluidParticle>& particles, bool isSubstep, JobSystem* pJobSystem, VerletStepState* pVerlet)
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.Density", measurement::Category::Physics);
    const float h = m_Settings.SmoothingRadius;
    NeighborSearch search = NeighborSearch::Grid;
    float searchRadius = h;
    if (pVerlet != nullptr && pVerlet->m_SearchRadius > h)
    {
        search = CanReuseVerletList(particles, *pVerlet) ? NeighborSearch::ReuseVerlet : NeighborSearch::BuildVerlet;
        searchRadius = pVerlet->m_SearchRadius;
    }
    if (search != NeighborSearch::ReuseVerlet)
    {
        m_SpatialHash.Build(particles);
        if (isSubstep == true)
        {
            // 診断TraceはGrid側で発行し、ここではCPUProfiler用の区間だけを追加します。
            measurement::CpuProfileScope bucketProfile("Physics.Fluid.SPH.PrepareNeighborBuckets");
            m_SpatialHash.PrepareNeighborBuckets(searchRadius);
        }
    }

    std::span<NeighborForceTerms> forceTerms;
    if (isSubstep == true)
    {
        // Jobは自身の粒子の項だけを書きます。再確保はJob投入前に完了させます。
        m_NeighborForceTerms.resize(particles.size());
        forceTerms = m_NeighborForceTerms;
    }

    std::size_t rangeCount = 1u;
#if RAVEN_PHYSICS_ENABLE_JOBS
    if (pJobSystem != nullptr && particles.size() >= 2u * MinimumParticlesPerDensityRange)
    {
        rangeCount += std::min({MaximumWorkerJobs, pJobSystem->GetWorkerCount(),
            particles.size() / MinimumParticlesPerDensityRange - 1u});
    }
#else
    (void)pJobSystem;
#endif

    std::span<uint64_t> forceWork;
    if (isSubstep == true)
    {
        if (rangeCount > 1u && particles.size() >= MinimumParticlesForWeightedForceRanges)
        {
            m_ForceWork.resize(particles.size());
            forceWork = m_ForceWork;
        }
        else
        {
            m_ForceWork.clear();
        }
    }

    DensityJobBuffer standaloneBuffer;
    std::span<DensityJobBuffer> ranges = isSubstep
        ? std::span<DensityJobBuffer>(m_DensityBuffers.data(), rangeCount)
        : std::span<DensityJobBuffer>(&standaloneBuffer, 1u);
    const std::size_t rangeSize = particles.size() / rangeCount;
    const std::size_t cacheLimit = isSubstep ? m_Settings.MaximumCachedNeighbors : 0u;
    for (std::size_t index = 0u; search != NeighborSearch::ReuseVerlet && index < rangeCount; ++index)
    {
        DensityJobBuffer& buffer = ranges[index];
        buffer.m_RangeBegin = index * rangeSize;
        buffer.m_RangeEnd = index + 1u == rangeCount ? particles.size() : (index + 1u) * rangeSize;
        buffer.m_CacheLimit = cacheLimit / rangeCount + (index < cacheLimit % rangeCount ? 1u : 0u);

        // 並列度を切り替えた後も、以前の大きな確保を足し合わせて総予算を超えないようにします。
        if (buffer.m_Neighbors.capacity() > buffer.m_CacheLimit)
        {
            std::vector<CachedNeighbor>().swap(buffer.m_Neighbors);
        }
        if (cacheLimit == 0u)
        {
            std::vector<std::size_t>().swap(buffer.m_Offsets);
        }
        else
        {
            const std::size_t offsetCount = buffer.m_RangeEnd - buffer.m_RangeBegin + 1u;
            if (buffer.m_Offsets.capacity() > offsetCount)
            {
                std::vector<std::size_t>().swap(buffer.m_Offsets);
            }
            buffer.m_Offsets.reserve(offsetCount);
            buffer.m_Offsets.resize(offsetCount);
            buffer.m_Offsets[0] = 0u;
        }
    }
    if (isSubstep == true)
    {
        for (std::size_t index = rangeCount; index < m_DensityBuffers.size(); ++index)
        {
            m_DensityBuffers[index] = {};
        }
    }

    std::size_t jobCount = 0u;
    {
        measurement::ProfiledTraceScope loopTrace("Physics.Fluid.SPH.DensityNeighborLoop",
            measurement::Category::Physics);
#if RAVEN_PHYSICS_ENABLE_JOBS
        if (rangeCount > 1u && m_ExecutionBackend == ExecutionBackend::JobGraph &&
            RunRangeGraph(*pJobSystem, rangeCount, [&](std::size_t index)
            {
                ComputeDensityRange(particles, ranges[index], forceTerms, search, searchRadius, forceWork);
            }))
        {
            jobCount = rangeCount;
        }
        else
        {
            std::array<std::future<void>, MaximumWorkerJobs> jobs;
            for (; jobCount + 1u < rangeCount; ++jobCount)
            {
                try
                {
                    // 位置・Mass・Gridは全Jobで読み取り専用です。各Jobは別々のDensityとBufferを書き込みます。
                    DensityJobBuffer& buffer = ranges[jobCount];
                    jobs[jobCount] = pJobSystem->Submit([this, &particles, &buffer, forceTerms, search, searchRadius, forceWork]()
                    {
                        ComputeDensityRange(particles, buffer, forceTerms, search, searchRadius, forceWork);
                    });
                }
                catch (...)
                {
                    break;
                }
                if (jobs[jobCount].valid() == false)
                {
                    break;
                }
            }

            try
            {
                // 投入に失敗した場合も、まだJobに渡していない範囲を呼び出し元で処理します。
                for (std::size_t index = jobCount; index < rangeCount; ++index)
                {
                    ComputeDensityRange(particles, ranges[index], forceTerms, search, searchRadius, forceWork);
                }
                for (std::size_t index = 0u; index < jobCount; ++index)
                {
                    jobs[index].get();
                }
            }
            catch (...)
            {
                // 近傍バッファの確保に失敗しても、借用中のJobが残ったまま呼び出し元に戻りません。
                for (auto& job : jobs)
                {
                    if (job.valid() == true)
                    {
                        job.wait();
                    }
                }
                throw;
            }
        }
#else
        ComputeDensityRange(particles, ranges[0], forceTerms, search, searchRadius, forceWork);
#endif
    }

    uint64_t candidateVisitCount = 0u;
    uint64_t acceptedNeighborCount = 0u;
    std::size_t cachedNeighborCount = 0u;
    std::size_t cachedRowCount = 0u;
    std::size_t overflowedRangeCount = 0u;
    std::size_t capacityBytes = 0u;
    for (const DensityJobBuffer& buffer : ranges)
    {
        candidateVisitCount += buffer.m_Candidates;
        acceptedNeighborCount += buffer.m_Accepted;
        cachedNeighborCount += buffer.m_Neighbors.size();
        cachedRowCount += buffer.m_CachedRowCount;
        overflowedRangeCount += buffer.m_HasOverflowed ? 1u : 0u;
        capacityBytes += buffer.m_Neighbors.capacity() * sizeof(CachedNeighbor)
            + buffer.m_Offsets.capacity() * sizeof(std::size_t);
    }
    if (forceWork.empty() == false)
    {
        // 均一な範囲では粒子数分割を維持し、累積値の作成と再分割を省きます。
        double minimumWorkPerParticle = std::numeric_limits<double>::max();
        double maximumWorkPerParticle = 0.0;
        for (const DensityJobBuffer& buffer : ranges)
        {
            const auto work = buffer.m_Candidates + ForceAcceptedNeighborWork * buffer.m_Accepted;
            const double average = static_cast<double>(work) / (buffer.m_RangeEnd - buffer.m_RangeBegin);
            minimumWorkPerParticle = std::min(minimumWorkPerParticle, average);
            maximumWorkPerParticle = std::max(maximumWorkPerParticle, average);
        }
        if (maximumWorkPerParticle < minimumWorkPerParticle * ForceWorkSkewRatio + ForceParticleWork)
        {
            m_ForceWork.clear();
        }
    }
    if (search != NeighborSearch::Grid)
    {
        const bool hasOverflowed = overflowedRangeCount > 0u;
        const bool isRebuilding = search == NeighborSearch::BuildVerlet;
        if (hasOverflowed == true)
        {
            // 拡張リストに欠けた行があれば、現位置のGridへ戻します。同じStep内では再試行しません。
            pVerlet->m_HasValidList = false;
            pVerlet->m_SearchRadius = 0.0f;
            cachedRowCount = 0u;
            measurement::CpuProfileScope bucketProfile("Physics.Fluid.SPH.PrepareNeighborBuckets");
            m_SpatialHash.PrepareNeighborBuckets(h);
        }
        else if (isRebuilding == true)
        {
            m_VerletReferencePositions.resize(particles.size());
            for (std::size_t index = 0u; index < particles.size(); ++index)
            {
                m_VerletReferencePositions[index] = particles[index].Position;
            }
            pVerlet->m_HasValidList = true;
        }

        RecordSPHCounter("Physics.Fluid.SPH.VerletRebuildCount", isRebuilding ? 1.0 : 0.0);
        RecordSPHCounter("Physics.Fluid.SPH.VerletReuseCount", isRebuilding ? 0.0 : 1.0);
        RecordSPHCounter("Physics.Fluid.SPH.VerletOverflowCount", hasOverflowed ? 1.0 : 0.0);
        if (hasOverflowed == false && acceptedNeighborCount > 0u)
        {
            const double ratio = static_cast<double>(cachedNeighborCount) / static_cast<double>(acceptedNeighborCount);
            RecordSPHCounter("Physics.Fluid.SPH.VerletCandidateExpansionRatio", ratio);
        }
    }
    if (pVerlet != nullptr)
    {
        RecordSPHCounter("Physics.Fluid.SPH.VerletReferenceCapacityBytes",
            static_cast<double>(m_VerletReferencePositions.capacity() * sizeof(math::Vec3)));
    }
    if (overflowedRangeCount > 0u && m_Settings.ReuseCompletedNeighborRowsOnOverflow == false)
    {
        cachedRowCount = 0u;
    }
    if (isSubstep == true)
    {
        RecordSPHCounter("Physics.Fluid.SPH.DensityJobCount", static_cast<double>(jobCount));
        RecordSPHCounter("Physics.Fluid.SPH.NeighborCacheCount", static_cast<double>(cachedNeighborCount));
        RecordSPHCounter("Physics.Fluid.SPH.NeighborCacheOverflow", overflowedRangeCount > 0u ? 1.0 : 0.0);
        RecordSPHCounter("Physics.Fluid.SPH.NeighborCacheOverflowedRangeCount",
            static_cast<double>(overflowedRangeCount));
        // 使用中の件数と区別して、再利用のため保持している行オフセットも含めます。
        RecordSPHCounter("Physics.Fluid.SPH.NeighborCacheCapacityBytes", static_cast<double>(capacityBytes));
        RecordSPHCounter("Physics.Fluid.SPH.NeighborCacheCompletedRowCount", static_cast<double>(cachedRowCount));
    }

    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.DensityNeighborCandidateCount",
        static_cast<double>(candidateVisitCount));
    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.DensityNeighborAcceptedCount",
        static_cast<double>(acceptedNeighborCount));
    measurement::RecordCounter("Physics.Fluid.SPH.DensityNeighborCandidateCount",
        static_cast<double>(candidateVisitCount), measurement::Category::Physics);
    measurement::RecordCounter("Physics.Fluid.SPH.DensityNeighborAcceptedCount",
        static_cast<double>(acceptedNeighborCount), measurement::Category::Physics);

    const double densityAcceptanceRatio = candidateVisitCount > 0u
        ? static_cast<double>(acceptedNeighborCount) / static_cast<double>(candidateVisitCount)
        : 0.0;
    const double averageDensityNeighbors = particles.empty() == false
        ? static_cast<double>(acceptedNeighborCount) / static_cast<double>(particles.size())
        : 0.0;

    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.DensityNeighborAcceptanceRatio",
        densityAcceptanceRatio);
    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.DensityAverageAcceptedNeighborsPerParticle",
        averageDensityNeighbors);
    if (cachedRowCount == 0u)
    {
        return {};
    }
    return ranges;
}

void SPHSolver::ComputeDensityRange(std::vector<FluidParticle>& particles, DensityJobBuffer& buffer,
    std::span<NeighborForceTerms> forceTerms, NeighborSearch search, float searchRadius,
    std::span<uint64_t> forceWork) const
{
    const float h = m_Settings.SmoothingRadius;
    const float hSq = h * h;
    const float searchRadiusSq = searchRadius * searchRadius;
    const float nearZeroDistanceSq = math::Epsilon * math::Epsilon;
    const std::size_t limit = buffer.m_CacheLimit;
    bool isCaching = buffer.m_Offsets.empty() == false;
    const bool hasViscosity = m_Settings.Viscosity > 0.0f;
    const bool usesSoA = forceTerms.empty() == false && m_ParticleLayout != ParticleLayout::AoS;
    const bool isReusing = search == NeighborSearch::ReuseVerlet;
    if (isReusing == false)
    {
        buffer.m_Neighbors.clear();
        buffer.m_CachedRowCount = 0u;
        buffer.m_HasOverflowed = false;
        buffer.m_IsVerlet = search == NeighborSearch::BuildVerlet;
    }
    // 総候補と半径内の候補は担当範囲内で集計し、同期後にProfilerへ登録します。
    uint64_t candidateVisitCount = 0u;
    uint64_t acceptedNeighborCount = 0u;

    const auto appendNeighbor = [&](uint32_t index, float distanceSquared)
    {
        if (buffer.m_Neighbors.size() == limit)
        {
            // 通常キャッシュの部分利用では途中の行を破棄します。Verletは全行が揃ったときだけ使います。
            isCaching = false;
            buffer.m_HasOverflowed = true;
            if (buffer.m_IsVerlet == false && m_Settings.ReuseCompletedNeighborRowsOnOverflow == true)
            {
                buffer.m_Neighbors.resize(buffer.m_Offsets[buffer.m_CachedRowCount]);
            }
            else
            {
                buffer.m_CachedRowCount = 0u;
            }
            return;
        }
        if (buffer.m_Neighbors.size() == buffer.m_Neighbors.capacity())
        {
            const std::size_t capacity = buffer.m_Neighbors.capacity();
            const std::size_t growth = std::max(InitialNeighborCapacity, capacity);
            buffer.m_Neighbors.reserve(capacity + std::min(growth, limit - capacity));
        }
        buffer.m_Neighbors.push_back({index, distanceSquared});
    };

    const auto computeRange = [&]<NeighborSearch Search, bool UsesSoA>()
    {
        for (std::size_t i = buffer.m_RangeBegin; i < buffer.m_RangeEnd; ++i)
        {
            const uint64_t previousCandidates = candidateVisitCount;
            const uint64_t previousAccepted = acceptedNeighborCount;
            FluidParticle& particle = particles[i];
            float density = 0.0f;
            const auto accumulateDensity = [&](float mass, float rSq)
            {
                // rho_i = sum_j m_j W(|x_i-x_j|, h)。self contributionも含めます。
                if (rSq <= hSq)
                {
                    ++acceptedNeighborCount;
                    density += std::max(0.0f, mass) * m_Kernel.EvaluatePoly6Density(rSq);
                }
            };
            const auto processCandidate = [&](uint32_t j, float rSq)
            {
                if constexpr (Search == NeighborSearch::BuildVerlet)
                {
                    // 後のSubstepでh内へ入る候補と、Densityに必要なselfを探索順で保持します。
                    if (isCaching == true && rSq <= searchRadiusSq)
                    {
                        appendNeighbor(j, rSq);
                    }
                }
                else if (isCaching == true && rSq <= hSq && j != i && rSq > nearZeroDistanceSq)
                {
                    // 厳密なh判定済みのForce候補だけを保存します。
                    appendNeighbor(j, rSq);
                }
            };
            if constexpr (Search == NeighborSearch::ReuseVerlet)
            {
                const std::size_t row = i - buffer.m_RangeBegin;
                const std::size_t begin = buffer.m_Offsets[row];
                const std::size_t end = buffer.m_Offsets[row + 1u];
                candidateVisitCount += end - begin;
                for (std::size_t index = begin; index < end; ++index)
                {
                    CachedNeighbor& cached = buffer.m_Neighbors[index];
                    const FluidParticle& neighbor = particles[cached.ParticleIndex];
                    cached.DistanceSquared = (particle.Position - neighbor.Position).LengthSq();
                    accumulateDensity(neighbor.Mass, cached.DistanceSquared);
                }
            }
            else
            {
                if constexpr (UsesSoA == false)
                {
                    m_SpatialHash.ForEachPreparedNeighborParticle(particle.Position, searchRadius, [&](uint32_t j)
                    {
                        ++candidateVisitCount;
                        if (j >= particles.size())
                        {
                            return;
                        }

                        const FluidParticle& neighbor = particles[j];
                        const float rSq = (particle.Position - neighbor.Position).LengthSq();
                        accumulateDensity(neighbor.Mass, rSq);
                        if constexpr (Search == NeighborSearch::BuildVerlet)
                        {
                            // 後のSubstepでh内へ入る候補と、Densityに必要なselfを探索順で保持します。
                            if (isCaching == true && rSq <= searchRadiusSq)
                            {
                                appendNeighbor(j, rSq);
                            }
                        }
                        else if (isCaching == true && rSq <= hSq && j != i && rSq > nearZeroDistanceSq)
                        {
                            // 厳密なh判定済みのForce候補だけを保存します。
                            appendNeighbor(j, rSq);
                        }
                    });
                }
                else
                {
                    const auto visitScalar = [&](uint32_t j)
                    {
                        const float rSq = (particle.Position - m_ParticleSoA.GetPosition(j)).LengthSq();
                        const float mass = m_ParticleSoA.m_Mass[m_ParticleSoA.m_IndexToSlot[j]];
                        accumulateDensity(mass, rSq);
                        processCandidate(j, rSq);
                    };
#if defined(_MSC_VER) && defined(_M_X64)
                    if (m_ParticleSoA.m_UsesAVX2)
                    {
                        std::array<uint32_t, SimdWidth> ids;
                        std::array<uint32_t, SimdWidth> slots;
                        std::size_t count = 0u;
                        m_SpatialHash.ForEachPreparedNeighborParticle(particle.Position, searchRadius, [&](uint32_t j)
                        {
                            ++candidateVisitCount;
                            if (j >= particles.size())
                            {
                                return;
                            }
                            ids[count] = j;
                            slots[count] = m_ParticleSoA.m_IndexToSlot[j];
                            ++count;
                            if (count == SimdWidth)
                            {
                                NeighborBatch batch;
                                std::array<float, SimdWidth> contributions;
                                EvaluateNeighborBatch(m_ParticleSoA.m_Position, slots, particle.Position, batch,
                                    m_ParticleSoA.m_Mass.data(), hSq, m_Kernel.m_Poly6Coefficient, contributions.data());
                                // SIMD後も候補訪問順に加算し、粒子インデックスでキャッシュへ保存します。
                                for (std::size_t lane = 0u; lane < SimdWidth; ++lane)
                                {
                                    const float rSq = batch.m_DistanceSquared[lane];
                                    if (rSq <= hSq)
                                    {
                                        density += contributions[lane];
                                        ++acceptedNeighborCount;
                                    }
                                    processCandidate(ids[lane], rSq);
                                }
                                count = 0u;
                            }
                        });
                        for (std::size_t lane = 0u; lane < count; ++lane)
                        {
                            visitScalar(ids[lane]);
                        }
                    }
                    else
#endif
                    {
                        m_SpatialHash.ForEachPreparedNeighborParticle(particle.Position, searchRadius, [&](uint32_t j)
                        {
                            ++candidateVisitCount;
                            if (j < particles.size())
                            {
                                visitScalar(j);
                            }
                        });
                    }
                }
                if (isCaching == true)
                {
                    ++buffer.m_CachedRowCount;
                    buffer.m_Offsets[buffer.m_CachedRowCount] = buffer.m_Neighbors.size();
                }
            }
            if (forceWork.empty() == false)
            {
                forceWork[i] = candidateVisitCount - previousCandidates
                    + ForceAcceptedNeighborWork * (acceptedNeighborCount - previousAccepted);
            }
            particle.Density = density;
            if (forceTerms.empty() == false)
            {
                particle.Pressure = EvaluatePressure(density);
                forceTerms[i] = EvaluateNeighborForceTerms(particle, hasViscosity);
            }
        }
    };

    // 比較モードの分岐は範囲ごとに行い、通常の候補ループへ持ち込みません。
    const auto computeLayout = [&]<NeighborSearch Search>()
    {
        if (usesSoA == true)
        {
            computeRange.template operator()<Search, true>();
        }
        else
        {
            computeRange.template operator()<Search, false>();
        }
    };
    switch (search)
    {
    case NeighborSearch::Grid:
        computeLayout.template operator()<NeighborSearch::Grid>();
        break;
    case NeighborSearch::BuildVerlet:
        computeLayout.template operator()<NeighborSearch::BuildVerlet>();
        break;
    case NeighborSearch::ReuseVerlet:
        computeLayout.template operator()<NeighborSearch::ReuseVerlet>();
        break;
    }
    buffer.m_Candidates = candidateVisitCount;
    buffer.m_Accepted = acceptedNeighborCount;
}

void SPHSolver::ComputePressure(std::vector<FluidParticle>& particles) const
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.Pressure", measurement::Category::Physics);
    for (FluidParticle& particle : particles)
    {
        particle.Pressure = EvaluatePressure(particle.Density);
    }
}

void SPHSolver::ComputeDensityAndPressure(std::vector<FluidParticle>& particles)
{
    ComputeDensity(particles);
    ComputePressure(particles);
}

float SPHSolver::EvaluatePressure(float density) const
{
    return m_Settings.PressureStiffness * (density - m_Settings.RestDensity);
}

SPHSolver::NeighborForceTerms SPHSolver::EvaluateNeighborForceTerms(
    const FluidParticle& particle, bool hasViscosity) const
{
    const float mass = std::max(0.0f, particle.Mass);
    if (mass <= math::Epsilon || particle.Density <= math::Epsilon)
    {
        return {};
    }

    return {mass, particle.Pressure / (particle.Density * particle.Density),
        hasViscosity ? 1.0f / particle.Density : 0.0f};
}

void SPHSolver::ComputeForces(std::vector<FluidParticle>& particles)
{
    m_SpatialHash.Build(particles);
    // 単独APIでは呼び出し側が渡したDensityとPressureから項を作ります。
    {
        measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.NeighborForceTerms",
            measurement::Category::Physics);
        const bool hasViscosity = m_Settings.Viscosity > 0.0f;
        m_NeighborForceTerms.resize(particles.size());
        for (std::size_t i = 0u; i < particles.size(); ++i)
        {
            m_NeighborForceTerms[i] = EvaluateNeighborForceTerms(particles[i], hasViscosity);
        }
    }
    ComputeForcesUsingCurrentGrid(particles, {}, nullptr);
}

void SPHSolver::PlanForceRanges(std::size_t particleCount, std::span<const DensityJobBuffer> cachedRanges,
    std::span<std::size_t> rangeEnds)
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.ForceRangePlanning",
        measurement::Category::Physics);
    uint64_t cumulativeWork = 0u;
    std::size_t cacheIndex = 0u;
    for (std::size_t index = 0u; index < particleCount; ++index)
    {
        uint64_t work = m_ForceWork[index];
        if (cachedRanges.empty() == false)
        {
            if (index == cachedRanges[cacheIndex].m_RangeEnd)
            {
                ++cacheIndex;
            }
            const auto& cache = cachedRanges[cacheIndex];
            const std::size_t row = index - cache.m_RangeBegin;
            if (row < cache.m_CachedRowCount)
            {
                // 完成行はGridを引かないため、実際に読む候補数で見積もります。
                work = ForceAcceptedNeighborWork * (cache.m_Offsets[row + 1u] - cache.m_Offsets[row]);
            }
        }
        cumulativeWork += work + ForceParticleWork;
        m_ForceWork[index] = cumulativeWork;
    }

    const uint64_t quotient = cumulativeWork / rangeEnds.size();
    const uint64_t remainder = cumulativeWork % rangeEnds.size();
    std::size_t rangeBegin = 0u;
    for (std::size_t index = 0u; index + 1u < rangeEnds.size(); ++index)
    {
        const std::size_t boundary = index + 1u;
        const uint64_t target = quotient * boundary + std::min<uint64_t>(remainder, boundary);
        const auto found = std::lower_bound(m_ForceWork.begin(), m_ForceWork.end(), target);
        const std::size_t end = static_cast<std::size_t>(found - m_ForceWork.begin()) + 1u;
        rangeEnds[index] = std::clamp(end, rangeBegin + MinimumParticlesPerWeightedForceRange,
            particleCount - (rangeEnds.size() - boundary) * MinimumParticlesPerWeightedForceRange);
        rangeBegin = rangeEnds[index];
    }
    rangeEnds.back() = particleCount;
}

void SPHSolver::ComputeForcesUsingCurrentGrid(
    std::vector<FluidParticle>& particles, std::span<const DensityJobBuffer> cachedRanges, JobSystem* pJobSystem, bool usesSoA)
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.Force", measurement::Category::Physics);
    std::size_t jobLimit = 0u;
#if RAVEN_PHYSICS_ENABLE_JOBS
    if (pJobSystem != nullptr && particles.size() >= MinimumParticlesForForceJobs)
    {
        // 呼び出し元も最後の範囲を担当するため、その1範囲を残します。
        jobLimit = std::min({MaximumWorkerJobs, pJobSystem->GetWorkerCount(),
            particles.size() / MinimumParticlesPerForceRange - 1u});
    }
#else
    (void)pJobSystem;
#endif

    std::array<std::future<ForceNeighborCounts>, MaximumWorkerJobs> jobs;
    std::size_t jobCount = 0u;
    std::size_t rangeBegin = 0u;
    const std::size_t rangeSize = particles.size() / (jobLimit + 1u);
    std::array<std::size_t, MaximumWorkerJobs + 1u> rangeEnds{};
    const bool isWeighted = jobLimit > 0u && m_ForceWork.size() == particles.size();
    if (isWeighted == true)
    {
        PlanForceRanges(particles.size(), cachedRanges,
            std::span<std::size_t>(rangeEnds.data(), jobLimit + 1u));
    }
    else
    {
        for (std::size_t index = 0u; index < jobLimit; ++index)
        {
            rangeEnds[index] = (index + 1u) * rangeSize;
        }
    }
    RecordSPHCounter("Physics.Fluid.SPH.ForceWeightedRangesUsed", isWeighted ? 1.0 : 0.0);
    const bool shouldMeasureJobs = measurement::IsCpuProfilingEnabled()
        || measurement::IsMeasurementsEnabled();
    const auto compute = [&](std::size_t begin, std::size_t end)
    {
        const auto start = shouldMeasureJobs ? Clock::now() : Clock::time_point{};
        auto result = ComputeForceRange(particles, begin, end, cachedRanges, usesSoA);
        if (shouldMeasureJobs == true)
        {
            result.m_Milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        }
        return result;
    };
    std::array<ForceNeighborCounts, MaximumWorkerJobs + 1u> graphResults{};
    rangeEnds[jobLimit] = particles.size();
#if RAVEN_PHYSICS_ENABLE_JOBS
    const bool usedGraph = jobLimit > 0u && m_ExecutionBackend == ExecutionBackend::JobGraph &&
        RunRangeGraph(*pJobSystem, jobLimit + 1u, [&](std::size_t index)
        {
            const auto begin = index == 0u ? 0u : rangeEnds[index - 1u];
            graphResults[index] = compute(begin, rangeEnds[index]);
        });
    if (usedGraph)
    {
        jobCount = jobLimit + 1u;
    }
    else if (jobLimit > 0u)
    {
        measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.ForceJobSubmit",
            measurement::Category::Physics);
        for (; jobCount < jobLimit; ++jobCount)
        {
            try
            {
                // Grid、近傍キャッシュ、前計算済みの項は読取専用です。
                // Jobは担当粒子のForceだけを書き、近傍粒子のForceは読みません。
                const std::size_t rangeEnd = rangeEnds[jobCount];
                jobs[jobCount] = pJobSystem->Submit([&compute, rangeBegin, rangeEnd]()
                {
                    return compute(rangeBegin, rangeEnd);
                });
            }
            catch (...)
            {
                // 投入済みJobが借用中のデータを保ち、未投入範囲を呼び出し元で処理します。
                break;
            }
            if (jobs[jobCount].valid() == false)
            {
                break;
            }
            rangeBegin = rangeEnds[jobCount];
        }
    }
#else
    const bool usedGraph = false;
    (void)compute;
#endif

    ForceNeighborCounts counts{};
    uint64_t minimumRangeCandidates = 0u;
    uint64_t maximumRangeCandidates = 0u;
    double minimumJobMilliseconds = std::numeric_limits<double>::max();
    double maximumJobMilliseconds = 0.0;
    try
    {
        if (usedGraph == false)
        {
            counts = ComputeForceRange(particles, rangeBegin, particles.size(), cachedRanges, usesSoA);
        }
        minimumRangeCandidates = usedGraph ? std::numeric_limits<uint64_t>::max() : counts.m_Candidates;
        maximumRangeCandidates = counts.m_Candidates;
        // 積分でPositionとVelocityを書き換える前に、借用中のJobをすべて完了させます。
        if (jobCount > 0u)
        {
            measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.ForceJobWait",
                measurement::Category::Physics);
            for (std::size_t index = 0u; index < jobCount; ++index)
            {
                const ForceNeighborCounts jobCounts = usedGraph ? graphResults[index] : jobs[index].get();
                minimumRangeCandidates = std::min(minimumRangeCandidates, jobCounts.m_Candidates);
                maximumRangeCandidates = std::max(maximumRangeCandidates, jobCounts.m_Candidates);
                counts.m_Candidates += jobCounts.m_Candidates;
                counts.m_Accepted += jobCounts.m_Accepted;
                minimumJobMilliseconds = std::min(minimumJobMilliseconds, jobCounts.m_Milliseconds);
                maximumJobMilliseconds = std::max(maximumJobMilliseconds, jobCounts.m_Milliseconds);
            }
        }
    }
    catch (...)
    {
        // 呼び出し元の計算やgetが失敗しても、粒子と近傍キャッシュの借用が終わるまで戻らない。
        // 残りはwaitだけで回収し、後続の例外で最初の失敗を上書きしない。
        for (std::size_t index = 0u; index < jobs.size(); ++index)
        {
            if (jobs[index].valid() == true)
            {
                jobs[index].wait();
            }
        }
        throw;
    }

    // Workerは区間別の計測値を返し、共有Profilerへの登録は同期後に行います。
    if (jobCount > 0u && shouldMeasureJobs == true)
    {
        RecordSPHCounter("Physics.Fluid.SPH.ForceRangeMinCandidateCount", static_cast<double>(minimumRangeCandidates));
        RecordSPHCounter("Physics.Fluid.SPH.ForceRangeMaxCandidateCount", static_cast<double>(maximumRangeCandidates));
        RecordSPHCounter("Physics.Fluid.SPH.ForceJobMinMilliseconds", minimumJobMilliseconds);
        RecordSPHCounter("Physics.Fluid.SPH.ForceJobMaxMilliseconds", maximumJobMilliseconds);
    }

    const uint64_t candidateVisitCount = counts.m_Candidates;
    const uint64_t acceptedNeighborCount = counts.m_Accepted;
    RecordSPHCounter("Physics.Fluid.SPH.ForceJobCount", static_cast<double>(jobCount));
    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.ForceNeighborCandidateCount",
        static_cast<double>(candidateVisitCount));
    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.ForceNeighborAcceptedCount",
        static_cast<double>(acceptedNeighborCount));
    measurement::RecordCounter("Physics.Fluid.SPH.ForceNeighborCandidateCount",
        static_cast<double>(candidateVisitCount), measurement::Category::Physics);
    measurement::RecordCounter("Physics.Fluid.SPH.ForceNeighborAcceptedCount",
        static_cast<double>(acceptedNeighborCount), measurement::Category::Physics);

    const double forceAcceptanceRatio = candidateVisitCount > 0u
        ? static_cast<double>(acceptedNeighborCount) / static_cast<double>(candidateVisitCount)
        : 0.0;
    const double averageForceNeighbors = particles.empty() == false
        ? static_cast<double>(acceptedNeighborCount) / static_cast<double>(particles.size())
        : 0.0;

    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.ForceNeighborAcceptanceRatio",
        forceAcceptanceRatio);
    measurement::AddCpuCounter(
        "Physics.Fluid.SPH.ForceAverageAcceptedNeighborsPerParticle",
        averageForceNeighbors);
}

SPHSolver::ForceNeighborCounts SPHSolver::ComputeForceRange(std::vector<FluidParticle>& particles,
    std::size_t rangeBegin, std::size_t rangeEnd,
    std::span<const DensityJobBuffer> cachedRanges, bool usesSoA) const noexcept
{
    const float h = m_Settings.SmoothingRadius;
    const float hSq = h * h;

    // Force側はself、無効Mass/Density、support radius外を除外した後の数をAcceptedとします。
    // Density側との差を見ることで、密度計算では有効でも力計算には使われない候補量も追跡できます。
    ForceNeighborCounts counts;

    std::size_t cacheIndex = 0u;
    while (cacheIndex + 1u < cachedRanges.size() && rangeBegin >= cachedRanges[cacheIndex].m_RangeEnd)
    {
        ++cacheIndex;
    }
    const auto computeRange = [&]<bool HasViscosity, bool UsesSoA>()
    {
        for (std::size_t i = rangeBegin; i < rangeEnd; ++i)
        {
            if (cacheIndex + 1u < cachedRanges.size() && i == cachedRanges[cacheIndex].m_RangeEnd)
            {
                ++cacheIndex;
            }
            FluidParticle& particle = particles[i];
            const NeighborForceTerms& selfTerms = m_NeighborForceTerms[i];
            const float massI = std::max(0.0f, particle.Mass);
            math::Vec3 force = m_Settings.Gravity * massI;
            if (selfTerms.Mass <= math::Epsilon)
            {
                particle.Force = force;
                continue;
            }

            const float pressureTermI = selfTerms.PressureOverDensitySquared;
            const float viscosityMassI = massI * m_Settings.Viscosity;
            const auto applyForce = [&](uint32_t neighborIndex, const math::Vec3& displacement, float rSq)
            {
                const NeighborForceTerms& terms = m_NeighborForceTerms[neighborIndex];
                if (terms.Mass <= math::Epsilon)
                {
                    return;
                }

                // ここまで通過したParticleだけがPressure / Viscosityの実際の相互作用に参加します。
                ++counts.m_Accepted;

                const float r = std::sqrt(rSq);
                if (r > h)
                {
                    // rSq <= hSqでも、平方根と境界値の丸めが異なる場合があります。
                    return;
                }
                const float remainingRadius = h - r;
                if (r > math::Epsilon)
                {
                    const float pressureTerm = pressureTermI + terms.PressureOverDensitySquared;
                    force += m_Kernel.EvaluateSpikyGradientInSupport(displacement, r, remainingRadius)
                        * (-massI * terms.Mass * pressureTerm);
                }

                if constexpr (HasViscosity)
                {
                    const auto neighborVelocity = UsesSoA ? m_ParticleSoA.GetVelocity(neighborIndex)
                        : particles[neighborIndex].Velocity;
                    // 相手の密度だけで割ると、密度の異なる対で力が相殺しない。両方の逆数の平均を使う。
                    const float inverseDensity = 0.5f * (selfTerms.InverseDensity + terms.InverseDensity);
                    force += (neighborVelocity - particle.Velocity)
                        * (viscosityMassI * terms.Mass * inverseDensity
                            * m_Kernel.EvaluateViscosityLaplacianInSupport(remainingRadius));
                }
            };

            const DensityJobBuffer* pCache = cachedRanges.empty() ? nullptr : &cachedRanges[cacheIndex];
            if (pCache != nullptr && i - pCache->m_RangeBegin < pCache->m_CachedRowCount)
            {
                const std::size_t row = i - pCache->m_RangeBegin;
                const std::size_t begin = pCache->m_Offsets[row];
                const std::size_t end = pCache->m_Offsets[row + 1u];
                counts.m_Candidates += end - begin;
                for (std::size_t index = begin; index < end; ++index)
                {
                    const CachedNeighbor& cached = pCache->m_Neighbors[index];
                    if (pCache->m_IsVerlet && (cached.DistanceSquared > hSq
                        || cached.DistanceSquared <= math::Epsilon * math::Epsilon))
                    {
                        continue;
                    }
                    const auto neighborPosition = UsesSoA ? m_ParticleSoA.GetPosition(cached.ParticleIndex)
                        : particles[cached.ParticleIndex].Position;
                    applyForce(cached.ParticleIndex, particle.Position - neighborPosition, cached.DistanceSquared);
                }
            }
            else
            {
                // 粒子近傍キャッシュの上限を超えても、同じSubstepの密度計算が準備したCell一覧は再利用できます。
                // 単独ComputeForcesや準備上限に達したGridでは、既存のCell探索へ戻ります。
                if constexpr (UsesSoA == false)
                {
                    m_SpatialHash.ForEachPreparedNeighborParticle(particle.Position, h, [&](uint32_t j)
                    {
                        ++counts.m_Candidates;
                        if (j >= particles.size() || j == static_cast<uint32_t>(i))
                        {
                            return;
                        }

                        const FluidParticle& neighbor = particles[j];
                        const math::Vec3 displacement = particle.Position - neighbor.Position;
                        const float rSq = displacement.LengthSq();
                        if (rSq <= math::Epsilon * math::Epsilon || rSq > hSq)
                        {
                            return;
                        }
                        applyForce(j, displacement, rSq);
                    });
                }
                else
                {
                    const auto applyCandidate = [&](uint32_t j, const math::Vec3& displacement, float rSq)
                    {
                        if (rSq > math::Epsilon * math::Epsilon && rSq <= hSq)
                        {
                            applyForce(j, displacement, rSq);
                        }
                    };
                    const auto applyScalar = [&](uint32_t j)
                    {
                        const auto neighborPosition = m_ParticleSoA.GetPosition(j);
                        const auto displacement = particle.Position - neighborPosition;
                        applyCandidate(j, displacement, displacement.LengthSq());
                    };
#if defined(_MSC_VER) && defined(_M_X64)
                    if (m_ParticleSoA.m_UsesAVX2)
                    {
                        std::array<uint32_t, SimdWidth> ids;
                        std::array<uint32_t, SimdWidth> slots;
                        std::size_t count = 0u;
                        m_SpatialHash.ForEachPreparedNeighborParticle(particle.Position, h, [&](uint32_t j)
                        {
                            ++counts.m_Candidates;
                            if (j >= particles.size() || j == i)
                            {
                                return;
                            }
                            ids[count] = j;
                            slots[count] = m_ParticleSoA.m_IndexToSlot[j];
                            ++count;
                            if (count == SimdWidth)
                            {
                                NeighborBatch batch;
                                EvaluateNeighborBatch(m_ParticleSoA.m_Position, slots, particle.Position, batch);
                                for (std::size_t lane = 0u; lane < SimdWidth; ++lane)
                                {
                                    applyCandidate(ids[lane], {batch.m_Dx[lane], batch.m_Dy[lane], batch.m_Dz[lane]},
                                        batch.m_DistanceSquared[lane]);
                                }
                                count = 0u;
                            }
                        });
                        for (std::size_t lane = 0u; lane < count; ++lane)
                        {
                            applyScalar(ids[lane]);
                        }
                    }
                    else
#endif
                    {
                        m_SpatialHash.ForEachPreparedNeighborParticle(particle.Position, h, [&](uint32_t j)
                        {
                            ++counts.m_Candidates;
                            if (j < particles.size() && j != i)
                            {
                                applyScalar(j);
                            }
                        });
                    }
                }
            }
            // 近傍の加算順は維持し、担当粒子のForceへの書き込みを1回にします。
            particle.Force = force;
        }
    };
    const auto computeLayout = [&]<bool HasViscosity>()
    {
        if (usesSoA == true)
        {
            computeRange.template operator()<HasViscosity, true>();
        }
        else
        {
            computeRange.template operator()<HasViscosity, false>();
        }
    };
    if (m_Settings.Viscosity > 0.0f)
    {
        computeLayout.template operator()<true>();
    }
    else
    {
        computeLayout.template operator()<false>();
    }

    return counts;
}

float SPHSolver::ComputeStableTimeStep(
    const std::vector<FluidParticle>& particles,
    float maximumDeltaTime) const
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.StableTimeStep",
        measurement::Category::Physics);
    if (maximumDeltaTime <= 0.0f)
    {
        return 0.0f;
    }
    if (m_Settings.StableTimeStepEnabled == false)
    {
        return maximumDeltaTime;
    }

    return ComputeStableTimeStep(ScanParticleStatistics(particles), maximumDeltaTime);
}

void SPHSolver::ParticleStatistics::Accumulate(const FluidParticle& particle, float mass)
{
    m_MaximumDensity = std::max(m_MaximumDensity, particle.Density);
    m_MaximumAbsolutePressure = std::max(m_MaximumAbsolutePressure, std::abs(particle.Pressure));
    m_MaximumSpeedSquared = std::max(m_MaximumSpeedSquared, LengthSquaredForStatistics(particle.Velocity));
    if (mass > math::Epsilon && std::isfinite(mass))
    {
        // Force二乗 / Mass二乗の大小を交差積で比較し、粒子ごとの除算と平方根を省きます。
        // float成分から作った双方の二乗の積は、有限値であればdoubleの範囲に収まります。
        const double forceSquared = LengthSquaredForStatistics(particle.Force);
        const double wideMass = mass;
        const double massSquared = wideMass * wideMass;
        if (forceSquared * m_MaximumAccelerationMassSquared > m_MaximumAccelerationForceSquared * massSquared)
        {
            m_MaximumAccelerationForceSquared = forceSquared;
            m_MaximumAccelerationMassSquared = massSquared;
            m_MaximumAccelerationMass = mass;
        }
    }
}

float SPHSolver::ParticleStatistics::GetMaximumSpeed() const
{
    return NarrowMagnitude(std::sqrt(m_MaximumSpeedSquared));
}

float SPHSolver::ParticleStatistics::GetMaximumAcceleration() const
{
    // 通常値は選ばれた粒子に対して従来のsqrt(float) / massを適用し、丸めを維持します。
    if (m_MaximumAccelerationForceSquared >= std::numeric_limits<float>::min()
        && m_MaximumAccelerationForceSquared <= std::numeric_limits<float>::max())
    {
        return std::sqrt(static_cast<float>(m_MaximumAccelerationForceSquared)) / m_MaximumAccelerationMass;
    }
    return NarrowMagnitude(std::sqrt(m_MaximumAccelerationForceSquared / m_MaximumAccelerationMassSquared));
}

SPHSolver::ParticleStatistics SPHSolver::ScanParticleStatistics(
    const std::vector<FluidParticle>& particles) const
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.InitialParticleStatistics",
        measurement::Category::Physics);
    ParticleStatistics statistics;
    for (const FluidParticle& particle : particles)
    {
        statistics.Accumulate(particle, std::max(0.0f, particle.Mass));
    }
    return statistics;
}

float SPHSolver::ComputeStableTimeStep(const ParticleStatistics& statistics, float maximumDeltaTime) const
{
    const float maximumSpeed = statistics.GetMaximumSpeed();
    const float maximumAcceleration = statistics.GetMaximumAcceleration();
    // 線形EOS p=k(rho-rho0) では c^2=dp/drho=k。数値的な特性速度としてsqrt(k)を使います。
    float speedOfSound = 0.0f;
    if (m_Settings.PressureStiffness > 0.0f)
    {
        speedOfSound = std::sqrt(m_Settings.PressureStiffness)
            * m_Settings.SpeedOfSoundScale;
    }

    float stableDt = maximumDeltaTime;
    const float characteristicSpeed = std::max(maximumSpeed, speedOfSound);
    if (m_Settings.CFLFactor > 0.0f && characteristicSpeed > math::Epsilon)
    {
        stableDt = std::min(
            stableDt,
            m_Settings.CFLFactor * m_Settings.SmoothingRadius / characteristicSpeed);
    }
    if (m_Settings.AccelerationTimeStepFactor > 0.0f
        && maximumAcceleration > math::Epsilon)
    {
        stableDt = std::min(
            stableDt,
            m_Settings.AccelerationTimeStepFactor
                * std::sqrt(m_Settings.SmoothingRadius / maximumAcceleration));
    }
    if (m_Settings.MinimumTimeStep > 0.0f)
    {
        stableDt = std::max(stableDt, m_Settings.MinimumTimeStep);
    }
    return std::min(stableDt, maximumDeltaTime);
}

void SPHSolver::Integrate(std::vector<FluidParticle>& particles, float deltaTime) const
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.Integrate", measurement::Category::Physics);
    if (deltaTime <= 0.0f)
    {
        return;
    }
    for (FluidParticle& particle : particles)
    {
        IntegrateParticle(particle, std::max(0.0f, particle.Mass), deltaTime);
    }
}

void SPHSolver::ResolveBoundary(std::vector<FluidParticle>& particles) const
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.ResolveBoundary", measurement::Category::Physics);
    if (m_Settings.BoundaryEnabled == false)
    {
        return;
    }
    const BoundaryBounds bounds = ComputeBoundaryBounds(m_Settings);
    for (FluidParticle& particle : particles)
    {
        ResolveParticleBoundary(particle, bounds, m_Settings.BoundaryRestitution);
    }
}

bool SPHSolver::CanReuseVerletList(const std::vector<FluidParticle>& particles, const VerletStepState& verlet) const
{
    if (verlet.m_HasValidList == false || particles.size() != m_VerletReferencePositions.size())
    {
        return false;
    }

    measurement::TraceScope trace("Physics.Fluid.SPH.VerletDisplacementCheck", measurement::Category::Physics);
    for (std::size_t index = 0u; index < particles.size(); ++index)
    {
        const auto& current = particles[index].Position;
        const auto& reference = m_VerletReferencePositions[index];
        const double dx = static_cast<double>(current.x) - reference.x;
        const double dy = static_cast<double>(current.y) - reference.y;
        const double dz = static_cast<double>(current.z) - reference.z;
        // 2粒子が接近する場合でも合計移動量がskinに達する前に作り直します。
        if ((dx * dx + dy * dy + dz * dz < verlet.m_MaximumDisplacementSquared) == false)
        {
            return false;
        }
    }
    return true;
}

SPHSolver::ParticleStatistics SPHSolver::AdvanceSubstep(
    std::vector<FluidParticle>& particles, float deltaTime, JobSystem* pJobSystem, VerletStepState* pVerlet)
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.Substep",
        measurement::Category::Physics);
    const bool usesSoA = m_ParticleLayout != ParticleLayout::AoS;
    if (usesSoA == true)
    {
        m_ParticleSoA.Build(particles, m_SpatialHash.GetCellSize(), m_ParticleLayout);
        RecordSPHCounter("Physics.Fluid.SPH.SoACapacityBytes", static_cast<double>(m_ParticleSoA.GetCapacityBytes()));
        RecordSPHCounter("Physics.Fluid.SPH.SoAAVX2Used", m_ParticleSoA.m_UsesAVX2 ? 1.0 : 0.0);
    }
    // Neighbor関係と圧力は位置に依存するため、各Substepで再計算します。
    const auto cachedRanges = ComputeDensity(particles, true, pJobSystem, pVerlet);
    ComputeForcesUsingCurrentGrid(particles, cachedRanges, pJobSystem, usesSoA);
    RecordSPHCounter("Physics.Fluid.SPH.ForceNeighborCacheUsed",
        cachedRanges.empty() ? 0.0 : 1.0);
    measurement::ProfiledTraceScope passTrace("Physics.Fluid.SPH.IntegrateBoundaryStatistics",
        measurement::Category::Physics);
    const BoundaryBounds bounds = m_Settings.BoundaryEnabled ? ComputeBoundaryBounds(m_Settings) : BoundaryBounds{};
    ParticleStatistics statistics;
    for (FluidParticle& particle : particles)
    {
        const float mass = std::max(0.0f, particle.Mass);
        IntegrateParticle(particle, mass, deltaTime);
        if (m_Settings.BoundaryEnabled == true)
        {
            // 無効Massで積分を省略した粒子もBox内へ戻し、反射後の速度をCFLへ渡します。
            ResolveParticleBoundary(particle, bounds, m_Settings.BoundaryRestitution);
        }
        statistics.Accumulate(particle, mass);
    }
    return statistics;
}

void SPHSolver::Step(std::vector<FluidParticle>& particles, float deltaTime, JobSystem* pJobSystem)
{
    measurement::ProfiledTraceScope trace("Physics.Fluid.SPH.Step", measurement::Category::Physics);

    m_LastSubstepCount = 0u;
    m_LastMinimumSubstepDeltaTime = 0.0f;
    m_LastSubstepLimitReached = false;
    if (std::isfinite(deltaTime) == false || deltaTime <= 0.0f || particles.empty())
    {
        return;
    }

#if RAVEN_PHYSICS_ENABLE_JOBS
    if (m_ExecutionBackend == ExecutionBackend::Serial || (pJobSystem != nullptr && pJobSystem->IsWorkerThread()))
    {
        // Jobs/Graphとも同一Poolの待機は禁止。借用を公開する前に直列へ切り替える。
        pJobSystem = nullptr;
    }
#else
    pJobSystem = nullptr;
#endif
    ParticleStatistics statistics;
    if (m_Settings.StableTimeStepEnabled == false)
    {
        statistics = AdvanceSubstep(particles, deltaTime, pJobSystem);
        m_LastSubstepCount = 1u;
        m_LastMinimumSubstepDeltaTime = deltaTime;
    }
    else
    {
        // 外部で並び替えや再初期化ができるため、有効なリストをStep間で引き継ぎません。
        VerletStepState verlet;
        VerletStepState* pVerlet = nullptr;
        if (m_Settings.VerletSkinScale > 0.0f && m_Settings.MaximumCachedNeighbors >= particles.size()
            && m_Settings.MaximumSubsteps > 1u)
        {
            const float h = m_Settings.SmoothingRadius;
            const float skin = h * m_Settings.VerletSkinScale;
            const float searchRadius = h + skin;
            // floatの距離判定と探索半径の丸めを見込み、skin/2よりわずかに早く再構築します。
            const double guard = 8.0 * std::numeric_limits<float>::epsilon() * searchRadius;
            const double maximumDisplacement = 0.5 * (std::min<double>(skin, static_cast<double>(searchRadius) - h) - guard);
            if (maximumDisplacement > 0.0 && std::isfinite(searchRadius * searchRadius))
            {
                verlet.m_SearchRadius = searchRadius;
                verlet.m_MaximumDisplacementSquared = maximumDisplacement * maximumDisplacement;
                pVerlet = &verlet;
            }
        }
        // 呼び出し元が前Step後に粒子を更新できるため、初回のCFLだけ再走査します。
        statistics = ScanParticleStatistics(particles);
        float remainingTime = deltaTime;
        float minimumSubstepDeltaTime = std::numeric_limits<float>::max();
        while (remainingTime > math::Epsilon
            && m_LastSubstepCount < m_Settings.MaximumSubsteps)
        {
            float substepDt = ComputeStableTimeStep(statistics, remainingTime);
            const uint32_t remainingSlots = m_Settings.MaximumSubsteps - m_LastSubstepCount;
            if (remainingSlots == 1u && substepDt + math::Epsilon < remainingTime)
            {
                // 安全なdtでは残時間を消化できない状態を記録し、最後のslotでFrame時間を消化します。
                m_LastSubstepLimitReached = true;
                substepDt = remainingTime;
            }
            if (substepDt <= 0.0f)
            {
                break;
            }
            substepDt = std::min(substepDt, remainingTime);
            statistics = AdvanceSubstep(particles, substepDt, pJobSystem, pVerlet);
            remainingTime -= substepDt;
            minimumSubstepDeltaTime = std::min(minimumSubstepDeltaTime, substepDt);
            ++m_LastSubstepCount;
        }
        if (m_LastSubstepCount > 0u)
        {
            m_LastMinimumSubstepDeltaTime = minimumSubstepDeltaTime;
        }
    }

    // 粒子走査中にProfilerを更新せず、最後のSubstepで得た統計をここで発行します。
    measurement::AddCpuCounter("Physics.Fluid.SPH.ParticleCount", static_cast<double>(particles.size()));
    measurement::AddCpuCounter("Physics.Fluid.SPH.SubstepCount", static_cast<double>(m_LastSubstepCount));
    measurement::AddCpuCounter("Physics.Fluid.SPH.MinimumSubstepMilliseconds",
        static_cast<double>(m_LastMinimumSubstepDeltaTime) * 1000.0);
    measurement::AddCpuCounter("Physics.Fluid.SPH.SubstepLimitReached",
        m_LastSubstepLimitReached ? 1.0 : 0.0);
    // Particle/Neighbor loopでは発行せず、Fixed Stepの集計値を同じFrame IDで記録します。
    measurement::RecordCounter("Physics.Fluid.SPH.ParticleCount",
        static_cast<double>(particles.size()), measurement::Category::Physics);
    measurement::RecordCounter("Physics.Fluid.SPH.SubstepCount",
        static_cast<double>(m_LastSubstepCount), measurement::Category::Physics);
    measurement::RecordCounter("Physics.Fluid.SPH.SubstepLimitReached",
        m_LastSubstepLimitReached ? 1.0 : 0.0, measurement::Category::Physics);
    measurement::AddCpuCounter("Physics.Fluid.SPH.MaximumDensity", static_cast<double>(statistics.m_MaximumDensity));
    measurement::AddCpuCounter("Physics.Fluid.SPH.MaximumAbsolutePressure",
        static_cast<double>(statistics.m_MaximumAbsolutePressure));
    measurement::AddCpuCounter("Physics.Fluid.SPH.MaximumSpeed", static_cast<double>(statistics.GetMaximumSpeed()));
    measurement::AddCpuCounter("Physics.Fluid.SPH.MaximumAcceleration",
        static_cast<double>(statistics.GetMaximumAcceleration()));
}

} // namespace ph
} // namespace Raven
