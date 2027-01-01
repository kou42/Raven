#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Raven::ph
{
namespace
{
struct RotationAxes
{
    math::Vec3 X{};
    math::Vec3 Y{};
    math::Vec3 Z{};
};

// TransformのEuler回転 Rx * Ry * Rz から、形状のローカル軸を取り出します。
// BoxとCapsuleで同じ軸の取り方を使い、回転の規約がずれないようにします。
RotationAxes ComputeRotationAxes(const math::Vec3& eulerRotation)
{
    math::Mat4 rotation = math::Mat4::Identity();
    rotation = math::Rotate(rotation, eulerRotation.x, math::Vec3{ 1.0f, 0.0f, 0.0f });
    rotation = math::Rotate(rotation, eulerRotation.y, math::Vec3{ 0.0f, 1.0f, 0.0f });
    rotation = math::Rotate(rotation, eulerRotation.z, math::Vec3{ 0.0f, 0.0f, 1.0f });

    RotationAxes axes{};
    axes.X = math::Vec3{ rotation[0][0], rotation[1][0], rotation[2][0] }.Normalized();
    axes.Y = math::Vec3{ rotation[0][1], rotation[1][1], rotation[2][1] }.Normalized();
    axes.Z = math::Vec3{ rotation[0][2], rotation[1][2], rotation[2][2] }.Normalized();
    return axes;
}

bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool IsUnitLength(const math::Vec3& value)
{
    return IsFinite(value) && std::abs(value.Length() - 1.0f) <= 1.0e-3f;
}
} // namespace

math::Mat4 ShapePose::GetTransform() const
{
    // TransformComponent::GetTransform()と同じ順序で掛け、同じ入力から同じ値を得ます。
    math::Mat4 transform = math::Mat4::Identity();
    transform = math::Translate(transform, Position);
    transform = math::Rotate(transform, Rotation.x, math::Vec3{ 1.0f, 0.0f, 0.0f });
    transform = math::Rotate(transform, Rotation.y, math::Vec3{ 0.0f, 1.0f, 0.0f });
    transform = math::Rotate(transform, Rotation.z, math::Vec3{ 0.0f, 0.0f, 1.0f });
    transform = math::Scale(transform, Scale);
    return transform;
}

bool TryBuildOBB(
    const ShapePose& pose,
    const math::Vec3& localOffset,
    const math::Vec3& halfExtents,
    OBB& outOBB)
{
    const math::Vec3 absoluteExtents{
        std::abs(halfExtents.x),
        std::abs(halfExtents.y),
        std::abs(halfExtents.z)
    };
    if (absoluteExtents.x <= 0.0f || absoluteExtents.y <= 0.0f || absoluteExtents.z <= 0.0f)
    {
        return false;
    }

    // TransformのEuler回転を使ってBoxローカル軸をワールドへ回し、OBBを構築します。
    const RotationAxes axes = ComputeRotationAxes(pose.Rotation);
    outOBB.Axis[0] = axes.X;
    outOBB.Axis[1] = axes.Y;
    outOBB.Axis[2] = axes.Z;
    outOBB.HalfExtents = absoluteExtents;
    // OffsetはOBB軸方向で適用し、回転後も期待どおりの局所位置を維持します。
    outOBB.Center = pose.Position
        + axes.X * localOffset.x
        + axes.Y * localOffset.y
        + axes.Z * localOffset.z;
    return true;
}

bool TryBuildCapsule(
    const ShapePose& pose,
    const math::Vec3& localOffset,
    float radius,
    float halfLength,
    Capsule& outCapsule)
{
    const float absoluteRadius = std::abs(radius);
    const float absoluteHalfLength = std::abs(halfLength);
    if (absoluteRadius <= 0.0f)
    {
        return false;
    }

    // Boxと同じTransform回転規約 Rx * Ry * Rz を利用します。
    // OffsetもColliderローカル座標として回転させるため、Ragdoll Bone姿勢に追従します。
    const RotationAxes axes = ComputeRotationAxes(pose.Rotation);
    const math::Vec3 center = pose.Position
        + axes.X * localOffset.x
        + axes.Y * localOffset.y
        + axes.Z * localOffset.z;

    outCapsule.SegmentA = center - axes.Y * absoluteHalfLength;
    outCapsule.SegmentB = center + axes.Y * absoluteHalfLength;
    outCapsule.Radius = absoluteRadius;
    return true;
}

bool TryBuildPlane(
    const math::Vec3& position,
    const math::Vec3& worldOffset,
    const math::Vec3& normal,
    float planeOffset,
    PlaneGeometry& outPlane)
{
    const float normalLengthSquared = normal.LengthSq();
    if (normalLengthSquared <= 1.0e-12f)
    {
        return false;
    }

    outPlane.Normal = normal / std::sqrt(normalLengthSquared);
    outPlane.Point = position + worldOffset + outPlane.Normal * planeOffset;
    return true;
}

bool IsValidShape(const SphereGeometry& sphere)
{
    return IsFinite(sphere.Center) && std::isfinite(sphere.Radius) && sphere.Radius > 0.0f;
}

bool IsValidShape(const PlaneGeometry& plane)
{
    return IsFinite(plane.Point) && IsUnitLength(plane.Normal);
}

bool IsValidShape(const OBB& box)
{
    constexpr float orthogonalTolerance = 1.0e-3f;
    return IsFinite(box.Center)
        && IsFinite(box.HalfExtents)
        && box.HalfExtents.x > 0.0f
        && box.HalfExtents.y > 0.0f
        && box.HalfExtents.z > 0.0f
        && IsUnitLength(box.Axis[0])
        && IsUnitLength(box.Axis[1])
        && IsUnitLength(box.Axis[2])
        && std::abs(math::Vec3::Dot(box.Axis[0], box.Axis[1])) <= orthogonalTolerance
        && std::abs(math::Vec3::Dot(box.Axis[1], box.Axis[2])) <= orthogonalTolerance
        && std::abs(math::Vec3::Dot(box.Axis[2], box.Axis[0])) <= orthogonalTolerance;
}

bool IsValidShape(const Capsule& capsule)
{
    // 両端が一致するCapsuleは球と同じ形になり、各関数が扱えるため有効とします。
    return IsFinite(capsule.SegmentA)
        && IsFinite(capsule.SegmentB)
        && std::isfinite(capsule.Radius)
        && capsule.Radius > 0.0f;
}

AABB ComputeBounds(const SphereGeometry& sphere)
{
    const math::Vec3 extents{ sphere.Radius, sphere.Radius, sphere.Radius };
    return AABB{ sphere.Center - extents, sphere.Center + extents };
}

AABB ComputeBounds(const OBB& box)
{
    // ========================================================================
    // OBB -> Broad Phase AABB
    // ========================================================================
    // Dynamic AABB Tree自体はAxis-Alignedのまま維持します。
    // OBBの各ローカル軸がworld X/Y/Zへどれだけ投影されるかを足し合わせると、
    // 回転Boxを完全に包むtight AABBのhalf extentsを得られます。
    //
    //   ex = |Ax.x|*hx + |Ay.x|*hy + |Az.x|*hz
    //
    // Y/Zも同様です。これによりBroad Phaseは既存実装を一切OBB化せず、
    // Narrow Phaseだけを高精度なOBB判定へ移行できます。
    const math::Vec3 extents{
        std::abs(box.Axis[0].x) * box.HalfExtents.x
            + std::abs(box.Axis[1].x) * box.HalfExtents.y
            + std::abs(box.Axis[2].x) * box.HalfExtents.z,
        std::abs(box.Axis[0].y) * box.HalfExtents.x
            + std::abs(box.Axis[1].y) * box.HalfExtents.y
            + std::abs(box.Axis[2].y) * box.HalfExtents.z,
        std::abs(box.Axis[0].z) * box.HalfExtents.x
            + std::abs(box.Axis[1].z) * box.HalfExtents.y
            + std::abs(box.Axis[2].z) * box.HalfExtents.z
    };
    return AABB{ box.Center - extents, box.Center + extents };
}

AABB ComputeBounds(const Capsule& capsule)
{
    // Capsuleの有限部分は中心線分をRadiusだけMinkowski膨張した形です。
    // よって線分両端の各成分min/maxへRadiusを足し引きするだけで、
    // 回転後のCapsuleを完全に包むtight AABBを得られます。
    const math::Vec3 radius{ capsule.Radius, capsule.Radius, capsule.Radius };
    AABB bounds{};
    bounds.Min = math::Vec3{
        std::min(capsule.SegmentA.x, capsule.SegmentB.x),
        std::min(capsule.SegmentA.y, capsule.SegmentB.y),
        std::min(capsule.SegmentA.z, capsule.SegmentB.z)
    } - radius;
    bounds.Max = math::Vec3{
        std::max(capsule.SegmentA.x, capsule.SegmentB.x),
        std::max(capsule.SegmentA.y, capsule.SegmentB.y),
        std::max(capsule.SegmentA.z, capsule.SegmentB.z)
    } + radius;
    return bounds;
}

AABB ComputeTransformedBounds(
    const math::Mat4& worldTransform,
    const math::Vec3& localOffset,
    const math::Vec3& localMinimum,
    const math::Vec3& localMaximum)
{
    // 回転・非一様Scaleを含む配置では、local AABBのMin/Maxだけを変換する方法では
    // world boundsを正しく包めません。8隅すべてをworldへ変換し、
    // 必ず全体を包含する保守的なAABBを作ります。
    const auto transformPoint = [&](const math::Vec3& localPoint)
    {
        const math::Vec4 worldPoint = worldTransform * math::Vec4{
            localPoint.x + localOffset.x,
            localPoint.y + localOffset.y,
            localPoint.z + localOffset.z,
            1.0f
        };
        return math::Vec3{ worldPoint.x, worldPoint.y, worldPoint.z };
    };

    math::Vec3 minimum = transformPoint(localMinimum);
    math::Vec3 maximum = minimum;
    for (uint32_t corner = 1u; corner < 8u; ++corner)
    {
        const math::Vec3 point = transformPoint(math::Vec3{
            (corner & 1u) != 0u ? localMaximum.x : localMinimum.x,
            (corner & 2u) != 0u ? localMaximum.y : localMinimum.y,
            (corner & 4u) != 0u ? localMaximum.z : localMinimum.z });
        minimum.x = std::min(minimum.x, point.x);
        minimum.y = std::min(minimum.y, point.y);
        minimum.z = std::min(minimum.z, point.z);
        maximum.x = std::max(maximum.x, point.x);
        maximum.y = std::max(maximum.y, point.y);
        maximum.z = std::max(maximum.z, point.z);
    }
    return AABB{ minimum, maximum };
}

} // namespace Raven::ph
