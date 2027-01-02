// Raven/Animation/SkeletalMeshDeformer.cpp
#include "Raven/Animation/SkeletalMeshDeformer.h"

#include <iostream>
#include <string>

#include "Raven/Animation/Skinning.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"

namespace Raven
{
SkeletalMeshDeformer::SkeletalMeshDeformer(
    Skeleton skeleton,
    SkinnedMeshData skinnedMeshData)
    : m_Skeleton(std::move(skeleton)),
      m_SkinnedMeshData(std::move(skinnedMeshData))
{
    // 最初は必ずBind Poseから開始します。
    // Animationが未接続でもUpdate()を呼べば元形状をそのまま再現できます。
    m_Pose.ResetToBindPose(m_Skeleton);

    // glTF由来SkeletonではRoot Joint外側のScene TransformをSkeletonPoseへ含めません。
    // 既存のBind PoseとinverseBindMatricesからその空間差を復元し、以後のSkinningで再利用します。
    m_BindSpaceCorrectionValid = TryBuildBindSpaceCorrection(
        m_Skeleton,
        m_Pose,
        m_SkeletonParentToMeshTransform,
        &m_BindSpaceCorrectionError);

    if (m_BindSpaceCorrectionValid == false)
    {
        std::cerr
            << "[SkeletalMeshDeformer] Bind Space補正の初期化に失敗しました: "
            << m_BindSpaceCorrectionError << '\n';
    }
}

void SkeletalMeshDeformer::Update(Mesh& mesh, float deltaTime)
{
    static_cast<void>(deltaTime);

    const Ref<MeshGeometry>& geometry = mesh.GetGeometry();
    if (geometry == nullptr)
    {
        return;
    }

    // Animation再生はまだ行わず、外部から設定済みのSkeletonPoseをそのままSkinningします。
    // これにより1/2 Boneの手動Pose TestをAnimationClipより先に検証できます。
    // MeshGeometryのRevisionが進むため、GPUへの転送は描画準備がまとめて行います。
    static_cast<void>(Deform(m_Skeleton, m_Pose, m_SkinnedMeshData, *geometry));
}

bool SkeletalMeshDeformer::Deform(
    const Skeleton& skeleton,
    const SkeletonPose& pose,
    const SkinnedMeshData& skinnedMeshData,
    MeshGeometry& geometry)
{
    if (m_BindSpaceCorrectionValid == false)
    {
        return false;
    }

    if (BuildSkinningMatrices(skeleton, pose, m_SkinningMatrices) == false)
    {
        return false;
    }

    // ========================================================================
    // Skeleton Parent Space -> Mesh Local Space
    // ========================================================================
    // BuildSkinningMatrices()はRaven Skeleton自身の数学だけを担当し、
    //
    //   SkeletonGlobal * InverseBind
    //
    // を生成します。
    //
    // Root Joint外側にTransformがあるglTFでは、Bind Poseから復元した基準空間補正を
    // 左から掛けてMesh Local Spaceへ戻します。
    //
    //   MeshLocalSkin = SkeletonParentToMesh
    //                 * SkeletonGlobal
    //                 * InverseBind
    //
    // 手作りSkeletonでは補正がIdentityになるため既存挙動と同一です。
    for (math::Mat4& skinningMatrix : m_SkinningMatrices)
    {
        skinningMatrix = m_SkeletonParentToMeshTransform * skinningMatrix;
    }

    return DeformWithMatrices(skeleton, skinnedMeshData, m_SkinningMatrices, geometry);
}

bool SkeletalMeshDeformer::DeformWithMatrices(
    const Skeleton& skeleton,
    const SkinnedMeshData& skinnedMeshData,
    const std::vector<math::Mat4>& skinningMatrices,
    MeshGeometry& geometry)
{
    if (geometry.GetGeometryUsage() != GeometryUsage::Dynamic)
    {
        return false;
    }

    const std::vector<MeshVertex>& sourceVertices = geometry.GetVertices();
    if (sourceVertices.size() != skinnedMeshData.GetVertexCount())
    {
        return false;
    }

    // CPU計算の成功後に既存Meshへ反映します。Color/UVなど位置以外は維持します。
    std::vector<math::Vec3> positions(sourceVertices.size());
    if (EvaluateSkinnedPositions(skeleton, skinnedMeshData, skinningMatrices, positions) == false)
    {
        return false;
    }

    std::vector<MeshVertex> deformedVertices = sourceVertices;
    for (std::size_t vertexIndex = 0; vertexIndex < positions.size(); ++vertexIndex)
    {
        deformedVertices[vertexIndex].Position = positions[vertexIndex];
    }

    return geometry.SetVertices(std::move(deformedVertices));
}

} // namespace Raven
