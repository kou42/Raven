#include "Raven/Physics/Collision/Geometry/TriangleMeshQuery.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::ph
{
namespace
{
bool BuildInverseMeshTransform(const ShapePose& pose, math::Mat4& outInverseTransform)
{
    constexpr float scaleEpsilon = 1.0e-8f;
    if (std::abs(pose.Scale.x) <= scaleEpsilon
        || std::abs(pose.Scale.y) <= scaleEpsilon
        || std::abs(pose.Scale.z) <= scaleEpsilon)
    {
        return false;
    }

    // ShapePose::GetTransform() = T * Rx * Ry * Rz * S なので、
    // inverseは S^-1 * Rz^-1 * Ry^-1 * Rx^-1 * T^-1 の順で構築します。
    const math::Mat4 inverseScale = math::Mat4::Scaling(math::Vec3{
        1.0f / pose.Scale.x,
        1.0f / pose.Scale.y,
        1.0f / pose.Scale.z
    });
    const math::Mat4 inverseRotationZ = math::Mat4::RotationZ(-pose.Rotation.z);
    const math::Mat4 inverseRotationY = math::Mat4::RotationY(-pose.Rotation.y);
    const math::Mat4 inverseRotationX = math::Mat4::RotationX(-pose.Rotation.x);
    const math::Mat4 inverseTranslation = math::Mat4::Translation(-pose.Position);
    outInverseTransform = inverseScale * inverseRotationZ * inverseRotationY * inverseRotationX * inverseTranslation;
    return true;
}

math::Vec3 TransformPointToMeshLocal(
    const math::Mat4& inverseTransform,
    const math::Vec3& meshOffset,
    const math::Vec3& worldPoint)
{
    const math::Vec4 localWithOffset = inverseTransform * math::Vec4{ worldPoint, 1.0f };
    return math::Vec3{
        localWithOffset.x - meshOffset.x,
        localWithOffset.y - meshOffset.y,
        localWithOffset.z - meshOffset.z
    };
}

math::Vec3 TransformDirectionToMeshLocal(const math::Mat4& inverseTransform, const math::Vec3& worldDirection)
{
    const math::Vec4 localDirection = inverseTransform * math::Vec4{ worldDirection, 0.0f };
    return math::Vec3{ localDirection.x, localDirection.y, localDirection.z };
}

math::Vec3 TransformMeshPoint(
    const math::Mat4& worldTransform,
    const math::Vec3& meshOffset,
    const math::Vec3& localPoint)
{
    const math::Vec4 worldPoint = worldTransform * math::Vec4{
        localPoint.x + meshOffset.x,
        localPoint.y + meshOffset.y,
        localPoint.z + meshOffset.z,
        1.0f
    };
    return math::Vec3{ worldPoint.x, worldPoint.y, worldPoint.z };
}

// Moller-Trumbore法で両面Triangleを判定します。
// determinantの符号でBack Faceを除外せず絶対値だけを見ることで、Terrain裏面からの
// Queryでも幾何交差自体は取得できます。返却NormalだけはRayと逆向きへ揃え、
// Ground Query側が常にHit面から外向きの法線として扱えるようにします。
bool RayCastTriangleTwoSided(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const math::Vec3& a,
    const math::Vec3& b,
    const math::Vec3& c,
    float& outFraction,
    math::Vec3& outNormal)
{
    constexpr float determinantEpsilon = 1.0e-8f;
    constexpr float normalLengthEpsilon = 1.0e-12f;

    const math::Vec3 edgeAB = b - a;
    const math::Vec3 edgeAC = c - a;
    const math::Vec3 p = math::Vec3::Cross(direction, edgeAC);
    const float determinant = math::Vec3::Dot(edgeAB, p);
    if (std::abs(determinant) <= determinantEpsilon)
    {
        return false;
    }

    const float inverseDeterminant = 1.0f / determinant;
    const math::Vec3 fromA = origin - a;
    const float barycentricU = math::Vec3::Dot(fromA, p) * inverseDeterminant;
    if (barycentricU < 0.0f || barycentricU > 1.0f)
    {
        return false;
    }

    const math::Vec3 q = math::Vec3::Cross(fromA, edgeAB);
    const float barycentricV = math::Vec3::Dot(direction, q) * inverseDeterminant;
    if (barycentricV < 0.0f || barycentricU + barycentricV > 1.0f)
    {
        return false;
    }

    const float fraction = math::Vec3::Dot(edgeAC, q) * inverseDeterminant;
    if (fraction < 0.0f || fraction > maxFraction)
    {
        return false;
    }

    math::Vec3 normal = math::Vec3::Cross(edgeAB, edgeAC);
    const float normalLengthSquared = normal.LengthSq();
    if (normalLengthSquared <= normalLengthEpsilon)
    {
        return false;
    }
    normal /= std::sqrt(normalLengthSquared);

    if (math::Vec3::Dot(normal, direction) > 0.0f)
    {
        normal = -normal;
    }

    outFraction = fraction;
    outNormal = normal;
    return true;
}
struct WorldTriangle
{
    math::Vec3 A{};
    math::Vec3 B{};
    math::Vec3 C{};
};

// 全三角形を、入力の並び順でワールド座標へ変換して渡します。範囲外Indexの三角形は飛ばします。
template <class Visitor>
void VisitAllTriangles(const TriangleMeshInstance& instance, Visitor&& visitor)
{
    const math::Mat4 worldTransform = instance.Pose.GetTransform();
    const std::size_t triangleCount = instance.Mesh.GetTriangleCount();
    for (std::size_t index = 0u; index < triangleCount; ++index)
    {
        TriangleIndices triangle{};
        if (instance.Mesh.TryGetTriangle(index, triangle) == false)
        {
            // 壊れたTriangleだけを除外し、残りの正常なTriangle判定は継続します。
            continue;
        }
        visitor(WorldTriangle{
            TransformMeshPoint(worldTransform, instance.Offset, instance.Mesh.GetPosition(triangle.IndexA)),
            TransformMeshPoint(worldTransform, instance.Offset, instance.Mesh.GetPosition(triangle.IndexB)),
            TransformMeshPoint(worldTransform, instance.Offset, instance.Mesh.GetPosition(triangle.IndexC)) });
    }
}

// BVHが返した候補だけを、候補の並び順で渡します。BVHとMeshの組が食い違っていても範囲外を読みません。
template <class Visitor>
void VisitCandidateTriangles(
    const TriangleMeshInstance& instance,
    const TriangleBVH& bvh,
    std::span<const uint32_t> candidates,
    Visitor&& visitor)
{
    const math::Mat4 worldTransform = instance.Pose.GetTransform();
    for (const uint32_t triangleIndex : candidates)
    {
        const TriangleBVH::Triangle* pTriangle = bvh.GetTriangle(triangleIndex);
        if (pTriangle == nullptr
            || instance.Mesh.IsInRange({ pTriangle->IndexA, pTriangle->IndexB, pTriangle->IndexC }) == false)
        {
            continue;
        }
        visitor(WorldTriangle{
            TransformMeshPoint(worldTransform, instance.Offset, instance.Mesh.GetPosition(pTriangle->IndexA)),
            TransformMeshPoint(worldTransform, instance.Offset, instance.Mesh.GetPosition(pTriangle->IndexB)),
            TransformMeshPoint(worldTransform, instance.Offset, instance.Mesh.GetPosition(pTriangle->IndexC)) });
    }
}

// 最も手前の交点だけを残します。見つかるたびに探索上限を縮めます。
class ClosestRayHit
{
public:
    ClosestRayHit(const math::Vec3& origin, const math::Vec3& direction, float maxFraction)
        : m_Origin(origin), m_Direction(direction), m_Fraction(maxFraction)
    {
    }

    void Test(const WorldTriangle& triangle)
    {
        float fraction = 0.0f;
        math::Vec3 normal{};
        if (RayCastTriangleTwoSided(
                m_Origin,
                m_Direction,
                m_Fraction,
                triangle.A,
                triangle.B,
                triangle.C,
                fraction,
                normal) == false)
        {
            return;
        }

        m_IsFound = true;
        m_Fraction = fraction;
        m_Normal = normal;
    }

    bool TryGetResult(float& outFraction, math::Vec3& outNormal) const
    {
        if (m_IsFound == false)
        {
            return false;
        }
        outFraction = m_Fraction;
        outNormal = m_Normal;
        return true;
    }

private:
    math::Vec3 m_Origin{};
    math::Vec3 m_Direction{};
    float m_Fraction = 0.0f;
    math::Vec3 m_Normal{};
    bool m_IsFound = false;
};

bool IsValidRay(const math::Vec3& direction, float maxFraction, const TriangleMeshInstance& instance)
{
    return maxFraction >= 0.0f
        && direction.LengthSq() > 1.0e-12f
        && instance.Mesh.GetVertexCount() >= 3u;
}

// ========================================================================
// Capsule - Triangle Mesh
// ========================================================================
// Capsuleを中心線分+Radiusへ還元し、各Triangleとの最近接距離を評価します。
// 複数Triangleへ同時に接触する場合、現段階では最大Penetrationの1面を代表接触として
// 採用します。Character ControllerのSlideとRigidBody Solverで同じ幾何判定を共有しつつ、
// 将来複数点Manifoldへ拡張しても公開APIを変えないための基礎実装です。
class DeepestCapsuleContact
{
public:
    explicit DeepestCapsuleContact(const Capsule& capsule)
        : m_Capsule(capsule), m_RadiusSquared(capsule.Radius * capsule.Radius)
    {
    }

    void Test(const WorldTriangle& triangle)
    {
        const math::Vec3& triangleA = triangle.A;
        const math::Vec3& triangleB = triangle.B;
        const math::Vec3& triangleC = triangle.C;
        const math::Vec3 rawTriangleNormal = math::Vec3::Cross(
            triangleB - triangleA,
            triangleC - triangleA);
        const float triangleNormalLengthSquared = rawTriangleNormal.LengthSq();
        if (triangleNormalLengthSquared <= 1.0e-12f)
        {
            return;
        }

        ++m_Statistics.NarrowPhaseTriangleTestCount;

        math::Vec3 capsulePoint{};
        math::Vec3 trianglePoint{};
        ClosestPointsSegmentTriangle(
            m_Capsule.SegmentA,
            m_Capsule.SegmentB,
            triangleA,
            triangleB,
            triangleC,
            capsulePoint,
            trianglePoint);

        const math::Vec3 delta = trianglePoint - capsulePoint;
        const float distanceSquared = delta.LengthSq();
        if (distanceSquared > m_RadiusSquared)
        {
            return;
        }

        ++m_Statistics.OverlapTriangleCount;

        float distance = 0.0f;
        math::Vec3 capsuleToMeshNormal{};
        if (distanceSquared > 1.0e-12f)
        {
            distance = std::sqrt(distanceSquared);
            capsuleToMeshNormal = delta / distance;
        }
        else
        {
            // 中心線分がTriangle面を横切る深いOverlapでは最近接差分から法線を作れないため、
            // 既存実装と同じくTriangle windingを基準にCapsule->Mesh方向へ揃えます。
            math::Vec3 obstacleNormal = rawTriangleNormal / std::sqrt(triangleNormalLengthSquared);
            if (math::Vec3::Dot(obstacleNormal, m_Capsule.Center() - trianglePoint) < 0.0f)
            {
                obstacleNormal = -obstacleNormal;
            }
            capsuleToMeshNormal = -obstacleNormal;
        }

        const float penetration = m_Capsule.Radius - distance;
        if (m_IsFound == true && penetration <= m_BestPenetration)
        {
            return;
        }

        const math::Vec3 capsuleSurface = capsulePoint + capsuleToMeshNormal * m_Capsule.Radius;
        m_IsFound = true;
        m_BestPenetration = penetration;
        m_BestNormal = capsuleToMeshNormal;
        m_BestPosition = (capsuleSurface + trianglePoint) * 0.5f;
    }

    bool TryGetResult(ContactGeometry& outContact, TriangleMeshContactStatistics* pStatistics) const
    {
        if (pStatistics != nullptr)
        {
            *pStatistics = m_Statistics;
        }
        if (m_IsFound == false || m_BestPenetration < 0.0f)
        {
            return false;
        }

        outContact = ContactGeometry{};
        outContact.Normal = m_BestNormal;
        ContactGeometryPoint point{};
        point.Position = m_BestPosition;
        point.Penetration = m_BestPenetration;
        outContact.AddPoint(point);
        return true;
    }

private:
    Capsule m_Capsule{};
    float m_RadiusSquared = 0.0f;
    bool m_IsFound = false;
    float m_BestPenetration = -std::numeric_limits<float>::max();
    math::Vec3 m_BestNormal{};
    math::Vec3 m_BestPosition{};
    TriangleMeshContactStatistics m_Statistics{};
};

bool IsValidCapsuleInput(const Capsule& capsule, const TriangleMeshInstance& instance)
{
    return capsule.Radius > 0.0f && instance.Mesh.GetVertexCount() >= 3u;
}
} // namespace

bool QueryTriangleBVHByWorldRay(
    const math::Vec3& worldOrigin,
    const math::Vec3& worldDirection,
    float maxFraction,
    const ShapePose& pose,
    const math::Vec3& offset,
    const TriangleBVH& bvh,
    std::vector<uint32_t>& outTriangleIndices,
    TriangleBVH::QueryStatistics* statistics)
{
    outTriangleIndices.clear();
    if (statistics != nullptr)
    {
        statistics->Clear();
    }

    math::Mat4 inverseTransform{};
    if (maxFraction < 0.0f
        || worldDirection.LengthSq() <= 1.0e-12f
        || bvh.IsEmpty() == true
        || BuildInverseMeshTransform(pose, inverseTransform) == false)
    {
        return false;
    }

    const math::Vec3 localOrigin = TransformPointToMeshLocal(inverseTransform, offset, worldOrigin);
    const math::Vec3 localDirection = TransformDirectionToMeshLocal(inverseTransform, worldDirection);
    if (localDirection.LengthSq() <= 1.0e-12f)
    {
        return false;
    }

    bvh.QueryRay(localOrigin, localDirection, maxFraction, outTriangleIndices, statistics);
    return true;
}

bool QueryTriangleBVHByWorldAABB(
    const AABB& worldBounds,
    const ShapePose& pose,
    const math::Vec3& offset,
    const TriangleBVH& bvh,
    std::vector<uint32_t>& outTriangleIndices,
    TriangleBVH::QueryStatistics* statistics)
{
    outTriangleIndices.clear();
    if (statistics != nullptr)
    {
        statistics->Clear();
    }

    math::Mat4 inverseTransform{};
    if (worldBounds.IsValid() == false
        || bvh.IsEmpty() == true
        || BuildInverseMeshTransform(pose, inverseTransform) == false)
    {
        return false;
    }

    math::Vec3 localMinimum{};
    math::Vec3 localMaximum{};
    bool initialized = false;
    for (int x = 0; x < 2; ++x)
    {
        for (int y = 0; y < 2; ++y)
        {
            for (int z = 0; z < 2; ++z)
            {
                const math::Vec3 worldCorner{
                    x == 0 ? worldBounds.Min.x : worldBounds.Max.x,
                    y == 0 ? worldBounds.Min.y : worldBounds.Max.y,
                    z == 0 ? worldBounds.Min.z : worldBounds.Max.z
                };
                const math::Vec3 localCorner = TransformPointToMeshLocal(
                    inverseTransform, offset, worldCorner);
                if (initialized == false)
                {
                    localMinimum = localCorner;
                    localMaximum = localCorner;
                    initialized = true;
                    continue;
                }

                localMinimum.x = std::min(localMinimum.x, localCorner.x);
                localMinimum.y = std::min(localMinimum.y, localCorner.y);
                localMinimum.z = std::min(localMinimum.z, localCorner.z);
                localMaximum.x = std::max(localMaximum.x, localCorner.x);
                localMaximum.y = std::max(localMaximum.y, localCorner.y);
                localMaximum.z = std::max(localMaximum.z, localCorner.z);
            }
        }
    }

    bvh.QueryAABB(localMinimum, localMaximum, outTriangleIndices, statistics);
    return true;
}

bool RayCastTriangleMesh(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TriangleMeshInstance& instance,
    float& outFraction,
    math::Vec3& outNormal)
{
    if (IsValidRay(direction, maxFraction, instance) == false)
    {
        return false;
    }

    ClosestRayHit hit(origin, direction, maxFraction);
    VisitAllTriangles(instance, [&](const WorldTriangle& triangle) { hit.Test(triangle); });
    return hit.TryGetResult(outFraction, outNormal);
}

bool RayCastTriangleMesh(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TriangleMeshInstance& instance,
    const TriangleBVH& bvh,
    std::span<const uint32_t> candidates,
    float& outFraction,
    math::Vec3& outNormal)
{
    if (IsValidRay(direction, maxFraction, instance) == false)
    {
        return false;
    }

    ClosestRayHit hit(origin, direction, maxFraction);
    VisitCandidateTriangles(instance, bvh, candidates, [&](const WorldTriangle& triangle) { hit.Test(triangle); });
    return hit.TryGetResult(outFraction, outNormal);
}

bool GenerateCapsuleTriangleMeshContact(
    const Capsule& capsule,
    const TriangleMeshInstance& instance,
    ContactGeometry& outContact,
    TriangleMeshContactStatistics* pStatistics)
{
    DeepestCapsuleContact contact(capsule);
    if (IsValidCapsuleInput(capsule, instance) == true)
    {
        VisitAllTriangles(instance, [&](const WorldTriangle& triangle) { contact.Test(triangle); });
    }
    return contact.TryGetResult(outContact, pStatistics);
}

bool GenerateCapsuleTriangleMeshContact(
    const Capsule& capsule,
    const TriangleMeshInstance& instance,
    const TriangleBVH& bvh,
    std::span<const uint32_t> candidates,
    ContactGeometry& outContact,
    TriangleMeshContactStatistics* pStatistics)
{
    DeepestCapsuleContact contact(capsule);
    if (IsValidCapsuleInput(capsule, instance) == true)
    {
        VisitCandidateTriangles(instance, bvh, candidates,
            [&](const WorldTriangle& triangle) { contact.Test(triangle); });
    }
    return contact.TryGetResult(outContact, pStatistics);
}

} // namespace Raven::ph
