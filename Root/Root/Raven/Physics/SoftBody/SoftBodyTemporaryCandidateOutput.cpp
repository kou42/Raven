#include "Raven/Physics/SoftBody/SoftBodyTriangleSpatialHashGrid.h"

#include <cstdint>

#include "Raven/Physics/Solver/PhysicsMeasurement.h"

namespace Raven
{
namespace ph
{

void SoftBodyTriangleSpatialHashGrid::GenerateParticleTriangleCandidates(
    const std::vector<SoftBodyParticle>& particles,
    std::vector<
        SoftBodyParticleTrianglePair,
        SolverTemporaryAllocator<SoftBodyParticleTrianglePair>>& outPairs) const
{
    outPairs.clear();

    uint64_t cellCandidateCount = 0u;
    uint64_t expandedAABBRejectCount = 0u;
    uint64_t topologyRejectCount = 0u;
    uint64_t planeTestCount = 0u;
    uint64_t planeRejectCount = 0u;
    uint64_t edgeHalfSpaceTestCount = 0u;
    uint64_t edgeHalfSpaceRejectCount = 0u;

    for (std::size_t particleIndex = 0u; particleIndex < particles.size(); ++particleIndex)
    {
        const uint32_t particleIndex32 = static_cast<uint32_t>(particleIndex);
        const math::Vec3& particlePosition = particles[particleIndex].Position;
        const CellCoord cell = ComputeCellCoord(particlePosition);
        const TriangleCellBucket* bucket = FindActiveBucket(cell);
        if (bucket == nullptr)
        {
            continue;
        }

        for (std::size_t bucketTriangleIndex = 0u;
             bucketTriangleIndex < bucket->TriangleIndices.Count;
             ++bucketTriangleIndex)
        {
            const uint32_t triangleIndex =
                bucket->TriangleIndices.Storage.data()[bucketTriangleIndex];
            if (m_DetailedProfilingEnabled)
            {
                ++cellCandidateCount;
            }

            if (triangleIndex >= m_BuildBounds.size())
            {
                if (m_DetailedProfilingEnabled)
                {
                    ++expandedAABBRejectCount;
                }
                continue;
            }

            const TriangleBuildBounds& bounds = m_BuildBounds[triangleIndex];
            if (bounds.Valid == false
                || particlePosition.x < bounds.Minimum.x
                || particlePosition.x > bounds.Maximum.x
                || particlePosition.y < bounds.Minimum.y
                || particlePosition.y > bounds.Maximum.y
                || particlePosition.z < bounds.Minimum.z
                || particlePosition.z > bounds.Maximum.z)
            {
                if (m_DetailedProfilingEnabled)
                {
                    ++expandedAABBRejectCount;
                }
                continue;
            }

            if (bounds.ParticleA == particleIndex32
                || bounds.ParticleB == particleIndex32
                || bounds.ParticleC == particleIndex32)
            {
                if (m_DetailedProfilingEnabled)
                {
                    ++topologyRejectCount;
                }
                continue;
            }

            if (bounds.PlaneValid)
            {
                if (m_DetailedProfilingEnabled)
                {
                    ++planeTestCount;
                }

                const float signedScaledDistance =
                    math::Vec3::Dot(bounds.PlaneNormal, particlePosition) - bounds.PlaneOffset;
                if (signedScaledDistance * signedScaledDistance
                    > bounds.PlaneDistanceThresholdSq)
                {
                    if (m_DetailedProfilingEnabled)
                    {
                        ++planeRejectCount;
                    }
                    continue;
                }
            }

            if (bounds.EdgeHalfSpaceValid)
            {
                if (m_DetailedProfilingEnabled)
                {
                    ++edgeHalfSpaceTestCount;
                }

                bool edgeHalfSpaceRejected = false;

                const float edgeABSignedScaled =
                    math::Vec3::Dot(bounds.EdgeABNormal, particlePosition) - bounds.EdgeABOffset;
                if (edgeABSignedScaled < 0.0f
                    && edgeABSignedScaled * edgeABSignedScaled > bounds.EdgeABDistanceThresholdSq)
                {
                    edgeHalfSpaceRejected = true;
                }

                if (edgeHalfSpaceRejected == false)
                {
                    const float edgeBCSignedScaled =
                        math::Vec3::Dot(bounds.EdgeBCNormal, particlePosition) - bounds.EdgeBCOffset;
                    if (edgeBCSignedScaled < 0.0f
                        && edgeBCSignedScaled * edgeBCSignedScaled > bounds.EdgeBCDistanceThresholdSq)
                    {
                        edgeHalfSpaceRejected = true;
                    }
                }

                if (edgeHalfSpaceRejected == false)
                {
                    const float edgeCASignedScaled =
                        math::Vec3::Dot(bounds.EdgeCANormal, particlePosition) - bounds.EdgeCAOffset;
                    if (edgeCASignedScaled < 0.0f
                        && edgeCASignedScaled * edgeCASignedScaled > bounds.EdgeCADistanceThresholdSq)
                    {
                        edgeHalfSpaceRejected = true;
                    }
                }

                if (edgeHalfSpaceRejected)
                {
                    if (m_DetailedProfilingEnabled)
                    {
                        ++edgeHalfSpaceRejectCount;
                    }
                    continue;
                }
            }

            SoftBodyParticleTrianglePair pair{};
            pair.ParticleIndex = particleIndex32;
            pair.TriangleIndex = triangleIndex;
            outPairs.push_back(pair);
        }
    }

    // 通常vector版と同じProfiler Counterを送ります。
    // Counter付きvectorへ切り替えたことでCandidate funnel自体が変化していないかも確認できます。
    if (m_DetailedProfilingEnabled && measurement::IsCpuProfilingEnabled())
    {
        const double candidateCount = static_cast<double>(cellCandidateCount);
        const double aabbRejectCount = static_cast<double>(expandedAABBRejectCount);
        const double aabbRejectRatio = cellCandidateCount > 0u
            ? aabbRejectCount / candidateCount
            : 0.0;

        const uint64_t aabbPassCount = cellCandidateCount - expandedAABBRejectCount;
        const double topologyRejectCountValue = static_cast<double>(topologyRejectCount);
        const double topologyRejectRatio = aabbPassCount > 0u
            ? topologyRejectCountValue / static_cast<double>(aabbPassCount)
            : 0.0;

        const double planeTestCountValue = static_cast<double>(planeTestCount);
        const double planeRejectCountValue = static_cast<double>(planeRejectCount);
        const double planeRejectRatio = planeTestCount > 0u
            ? planeRejectCountValue / planeTestCountValue
            : 0.0;

        const double edgeHalfSpaceTestCountValue = static_cast<double>(edgeHalfSpaceTestCount);
        const double edgeHalfSpaceRejectCountValue = static_cast<double>(edgeHalfSpaceRejectCount);
        const double edgeHalfSpaceRejectRatio = edgeHalfSpaceTestCount > 0u
            ? edgeHalfSpaceRejectCountValue / edgeHalfSpaceTestCountValue
            : 0.0;
        const double closestPointCandidateCount = static_cast<double>(outPairs.size());

        measurement::AddCpuCounter("SoftBody.TriangleHash.CellCandidateCount", candidateCount);
        measurement::AddCpuCounter("SoftBody.TriangleHash.ExpandedAABBRejectCount", aabbRejectCount);
        measurement::AddCpuCounter("SoftBody.TriangleHash.ExpandedAABBRejectRatio", aabbRejectRatio);
        measurement::AddCpuCounter("SoftBody.TriangleHash.TopologyRejectCount", topologyRejectCountValue);
        measurement::AddCpuCounter("SoftBody.TriangleHash.TopologyRejectRatio", topologyRejectRatio);
        measurement::AddCpuCounter("SoftBody.TriangleHash.PlaneTestCount", planeTestCountValue);
        measurement::AddCpuCounter("SoftBody.TriangleHash.PlaneRejectCount", planeRejectCountValue);
        measurement::AddCpuCounter("SoftBody.TriangleHash.PlaneRejectRatio", planeRejectRatio);
        measurement::AddCpuCounter("SoftBody.TriangleHash.EdgeHalfSpaceTestCount", edgeHalfSpaceTestCountValue);
        measurement::AddCpuCounter("SoftBody.TriangleHash.EdgeHalfSpaceRejectCount", edgeHalfSpaceRejectCountValue);
        measurement::AddCpuCounter("SoftBody.TriangleHash.EdgeHalfSpaceRejectRatio", edgeHalfSpaceRejectRatio);
        measurement::AddCpuCounter("SoftBody.TriangleHash.ClosestPointCandidateCount", closestPointCandidateCount);
    }
}

} // namespace ph
} // namespace Raven
