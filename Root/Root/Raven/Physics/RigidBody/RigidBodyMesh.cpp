#include "Raven/Physics/RigidBody/RigidBodyMesh.h"

#include <algorithm>

#include "Raven/Physics/RigidBody/RigidBodyKernel.h"

namespace Raven::ph
{

std::shared_ptr<const RigidBodyMesh> RigidBodyMesh::Create(
    std::span<const math::Vec3> positions,
    std::span<const std::uint32_t> indices)
{
    if (positions.empty() == true)
    {
        return nullptr;
    }

    // コンストラクタを公開しないため、std::make_sharedは使えません。
    std::shared_ptr<RigidBodyMesh> pMesh(new RigidBodyMesh());
    pMesh->m_Positions.assign(positions.begin(), positions.end());
    pMesh->m_Indices.assign(indices.begin(), indices.end());

    // 境界は全頂点から求めるため、三角形が使わない頂点も有限であることを確認します。
    pMesh->m_LocalMinimum = positions.front();
    pMesh->m_LocalMaximum = positions.front();
    for (const math::Vec3& position : positions)
    {
        if (IsFiniteCenterOfMassVector(position) == false)
        {
            return nullptr;
        }
        for (int axis = 0; axis < 3; ++axis)
        {
            pMesh->m_LocalMinimum[axis] = std::min(pMesh->m_LocalMinimum[axis], position[axis]);
            pMesh->m_LocalMaximum[axis] = std::max(pMesh->m_LocalMaximum[axis], position[axis]);
        }
    }

    if (pMesh->m_BVH.Build(pMesh->GetView()) == false)
    {
        return nullptr;
    }
    return pMesh;
}

} // namespace Raven::ph
