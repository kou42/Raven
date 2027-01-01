#include "Raven/Physics/Collision/Geometry/ShapeContact.h"

#include <cmath>
#include <cstdint>

#include "Raven/Physics/Collision/Geometry/OBBGeometry.h"

namespace Raven::ph
{
bool GenerateBoxPlaneContact(
    const OBB& box,
    const PlaneGeometry& plane,
    ContactGeometry& outContact)
{
    const math::Vec3 planeNormal = plane.Normal;

    outContact = ContactGeometry{};
    // Ravenの既存Sphere-Planeと同じく、法線はA(Box)からB(Plane)へ向けます。
    outContact.Normal = -planeNormal;

    // 回転OBBの8頂点をワールド空間で調べます。
    // 平面の負側へ入った頂点が実際の支持候補となり、最大4点をManifoldへ保存します。
    for (int vertexIndex = 0; vertexIndex < 8; ++vertexIndex)
    {
        const float sx = (vertexIndex & 1) ? 1.0f : -1.0f;
        const float sy = (vertexIndex & 2) ? 1.0f : -1.0f;
        const float sz = (vertexIndex & 4) ? 1.0f : -1.0f;

        const math::Vec3 vertex = box.Center
            + box.Axis[0] * (box.HalfExtents.x * sx)
            + box.Axis[1] * (box.HalfExtents.y * sy)
            + box.Axis[2] * (box.HalfExtents.z * sz);

        const float signedDistance = math::Vec3::Dot(vertex - plane.Point, planeNormal);
        if (signedDistance > 0.0f)
        {
            continue;
        }

        ContactGeometryPoint point{};
        // Solverが平面上の正しいlever armを使えるよう、接触位置をPlaneへ射影します。
        point.Position = vertex - planeNormal * signedDistance;
        point.Penetration = -signedDistance;
        point.Feature.TypeA = ContactFeatureType::Vertex;
        point.Feature.IndexA = static_cast<uint8_t>(vertexIndex);
        point.Feature.TypeB = ContactFeatureType::Face;
        point.Feature.IndexB = 0;
        outContact.AddPoint(point);
    }

    return outContact.PointCount > 0;
}

// Planeに対するRayCastです。
// Planeは無限形状なのでBroad Phase Treeには載せず直接判定します。
// ----------------------------------------------------------------------------
// 平面コライダーに対して、平面方程式を用いてワールド空間上のレイ交差を求めます。
bool RayCastPlane(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const PlaneGeometry& plane,
    float& outFraction,
    math::Vec3& outNormal)
{
    const math::Vec3 normal = plane.Normal;
    if (normal.LengthSq() <= 1.0e-12f)
    {
        return false;
    }

    const float denominator = math::Vec3::Dot(normal, direction);
    const float distance = math::Vec3::Dot(
        normal,
        origin - plane.Point);

    if (std::abs(denominator) <= 1.0e-8f)
    {
        // RayとPlaneが平行で、始点がPlane上でもない場合は交差しません。
        if (std::abs(distance) > 1.0e-6f)
        {
            return false;
        }

        outFraction = 0.0f;
        outNormal = normal;
        return true;
    }

    const float fraction = -distance / denominator;
    if (fraction < 0.0f || fraction > maxFraction)
    {
        return false;
    }

    outFraction = fraction;
    outNormal = denominator < 0.0f ? normal : -normal;
    return true;
}

} // namespace Raven::ph
