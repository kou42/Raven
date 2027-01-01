#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/TriangleBVH.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshView.h"

namespace Raven::ph
{

// ============================================================================
// RigidBodyMesh
// ============================================================================
// RigidBodyWorldの静的な三角形Meshです。頂点・Index・BVH・境界を所有し、作成後は変わりません。
// 複数の剛体とWorldからshared_ptrで共有できます。入力の配列は複製するため、作成後に解放できます。
class RigidBodyMesh
{
public:
    // indicesが空の場合は、頂点3個ずつを1三角形とします。範囲外のIndexを含む三角形は使いません。
    // 非有限の頂点がある場合と、使える三角形がない場合はnullptrを返します。
    static std::shared_ptr<const RigidBodyMesh> Create(
        std::span<const math::Vec3> positions,
        std::span<const std::uint32_t> indices = {});

    // m_BVHと境界は自身の配列から作るため、作成後に複製・移動させません。
    RigidBodyMesh(const RigidBodyMesh&) = delete;
    RigidBodyMesh& operator=(const RigidBodyMesh&) = delete;

    TriangleMeshView GetView() const { return TriangleMeshView(m_Positions, m_Indices); }
    const TriangleBVH& GetBVH() const { return m_BVH; }
    const math::Vec3& GetLocalMinimum() const { return m_LocalMinimum; }
    const math::Vec3& GetLocalMaximum() const { return m_LocalMaximum; }

private:
    RigidBodyMesh() = default;

    std::vector<math::Vec3> m_Positions;
    std::vector<std::uint32_t> m_Indices;
    TriangleBVH m_BVH;
    math::Vec3 m_LocalMinimum{};
    math::Vec3 m_LocalMaximum{};
};

} // namespace Raven::ph
