#include "Raven/Physics/Collision/Geometry/ShapeContact.h"

#include <algorithm>
#include <cmath>

#include "Raven/Physics/Collision/Geometry/OBBGeometry.h"

namespace Raven::ph
{
// Sphere-Sphere判定:
// 中心距離と半径和の比較で接触を判定し、法線はA->B方向で定義します。
// 重なり中心が同一点に近い退化ケースでは、固定法線で安定化します。
bool GenerateSphereSphereContact(
    const SphereGeometry& sphereA,
    const SphereGeometry& sphereB,
    ContactGeometry& outContact)
{
    const float radiusA = sphereA.Radius;
    const float radiusB = sphereB.Radius;
    if (radiusA <= 0.0f || radiusB <= 0.0f)
    {
        return false;
    }

    const math::Vec3 centerA = sphereA.Center;
    const math::Vec3 centerB = sphereB.Center;
    const math::Vec3 centerDelta = centerB - centerA;
    const float distanceSquared = centerDelta.LengthSq();
    const float radiusSum = radiusA + radiusB;

    if (distanceSquared > radiusSum * radiusSum)
    {
        return false;
    }

    constexpr float CenterEpsilonSquared = 1.0e-12f;
    math::Vec3 normal{ 1.0f, 0.0f, 0.0f };
    float centerDistance = 0.0f;

    if (distanceSquared > CenterEpsilonSquared)
    {
        centerDistance = std::sqrt(distanceSquared);
        normal = centerDelta / centerDistance;
    }

    ContactGeometryPoint point{};
    point.Position = ((centerA + normal * radiusA) + (centerB - normal * radiusB)) * 0.5f;
    point.Penetration = radiusSum - centerDistance;

    outContact = ContactGeometry{};
    outContact.Normal = normal;
    outContact.AddPoint(point);
    return true;
}

// Sphere-Plane判定:
// 球中心と平面の符号付き距離を使って貫通量を算出します。
// 法線はマニホールド規約に合わせて A(Sphere) -> B(Plane) 向きへ揃えます。
bool GenerateSpherePlaneContact(
    const SphereGeometry& sphere,
    const PlaneGeometry& plane,
    ContactGeometry& outContact)
{
    const float sphereRadius = sphere.Radius;
    if (sphereRadius <= 0.0f)
    {
        return false;
    }

    const math::Vec3 planeNormal = plane.Normal;
    const math::Vec3 sphereCenter = sphere.Center;
    const float signedDistance = math::Vec3::Dot(sphereCenter - plane.Point, planeNormal);

    if (signedDistance > sphereRadius)
    {
        return false;
    }

    ContactGeometryPoint point{};
    point.Position = sphereCenter - planeNormal * signedDistance;
    point.Penetration = sphereRadius - signedDistance;

    outContact = ContactGeometry{};
    outContact.Normal = -planeNormal;
    outContact.AddPoint(point);
    return true;
}

// Sphere-Box判定:
// 1) OBBローカル空間で最近接点を求める
// 2) 球中心との距離で接触判定
// 3) 球中心がOBB内部なら最短脱出面を使って法線を決定
// という3段構成で、回転Boxにも安定に対応します。
bool GenerateSphereBoxContact(
    const SphereGeometry& sphere,
    const OBB& box,
    ContactGeometry& outContact)
{
    const float radius = sphere.Radius;
    if (radius <= 0.0f)
    {
        return false;
    }

    const math::Vec3 sphereCenter = sphere.Center;

    // ========================================================================
    // Sphere - OBB closest point
    // ========================================================================
    // Sphere中心をBoxローカル空間へ落とせば、回転していても問題は単純な
    // local AABBへのclampになります。得られたlocal closest pointを再びworldへ戻します。
    const math::Vec3 localCenter = box.ToLocalPoint(sphereCenter);
    const math::Vec3 localClosest{
        std::clamp(localCenter.x, -box.HalfExtents.x, box.HalfExtents.x),
        std::clamp(localCenter.y, -box.HalfExtents.y, box.HalfExtents.y),
        std::clamp(localCenter.z, -box.HalfExtents.z, box.HalfExtents.z)
    };
    math::Vec3 contactPosition = box.ToWorldPoint(localClosest);

    const math::Vec3 sphereToBox = contactPosition - sphereCenter;
    const float distanceSquared = sphereToBox.LengthSq();
    if (distanceSquared > radius * radius)
    {
        return false;
    }

    math::Vec3 normal{};
    float penetration = 0.0f;

    if (distanceSquared > 1.0e-12f)
    {
        const float distance = std::sqrt(distanceSquared);
        normal = sphereToBox / distance; // A=Sphere -> B=Box
        penetration = radius - distance;
    }
    else
    {
        // Sphere中心がOBB内部の場合は6面までのローカル距離を比較します。
        // 最短の面を脱出面とし、そのworld方向の反対をA->B法線にします。
        int faceAxis = 0;
        float faceSign = localCenter.x >= 0.0f ? 1.0f : -1.0f;
        float faceDistance = box.HalfExtents.x - std::abs(localCenter.x);

        for (int axis = 1; axis < 3; ++axis)
        {
            const float candidateDistance = box.HalfExtents[axis] - std::abs(localCenter[axis]);
            if (candidateDistance < faceDistance)
            {
                faceAxis = axis;
                faceSign = localCenter[axis] >= 0.0f ? 1.0f : -1.0f;
                faceDistance = candidateDistance;
            }
        }

        math::Vec3 localContact = localCenter;
        localContact[faceAxis] = box.HalfExtents[faceAxis] * faceSign;
        contactPosition = box.ToWorldPoint(localContact);

        const math::Vec3 exitDirection = box.Axis[faceAxis] * faceSign;
        normal = -exitDirection;
        penetration = radius + faceDistance;
    }

    ContactGeometryPoint point{};
    point.Position = contactPosition;
    point.Penetration = std::max(penetration, 0.0f);

    outContact = ContactGeometry{};
    outContact.Normal = normal;
    outContact.AddPoint(point);
    return true;
}

// Sphereに対するRayCastです。
// 二次方程式を解き、maxFraction以内で最も手前の交点を返します。
// -----------------------------------------------------------------------
// 球体とレイの交差方程式を解き、レイ上で最も近いヒット位置を返します。
bool RayCastSphere(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const SphereGeometry& sphere,
    float& outFraction,
    math::Vec3& outNormal)
{
    const math::Vec3 m = origin - sphere.Center;
    const float a = math::Vec3::Dot(direction, direction);
    if (a <= 1.0e-12f)
    {
        return false;
    }

    const float c = math::Vec3::Dot(m, m) - sphere.Radius * sphere.Radius;
    if (c <= 0.0f)
    {
        // Ray始点がSphere内部の場合はfraction=0として扱います。
        // -----------------------------------------------------------------------
        // 二次方程式 a*t^2 + 2b*t + c = 0 を解いて最短交点を選択します。
        // tは origin + direction * t のパラメータです。
        outFraction = 0.0f;
        const float lengthSquared = m.LengthSq();
        outNormal = lengthSquared > 1.0e-12f
            ? m / std::sqrt(lengthSquared)
            : -direction.Normalized();
        return true;
    }

    const float b = math::Vec3::Dot(m, direction);
    const float discriminant = b * b - a * c;
    if (discriminant < 0.0f)
    {
        return false;
    }

    outFraction = (-b - std::sqrt(discriminant)) / a;
    if (outFraction < 0.0f || outFraction > maxFraction)
    {
        return false;
    }

    outNormal = (origin + direction * outFraction - sphere.Center).Normalized();
    return true;
}

} // namespace Raven::ph
