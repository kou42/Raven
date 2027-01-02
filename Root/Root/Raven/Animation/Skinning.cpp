// Raven/Animation/Skinning.cpp
#include "Raven/Animation/Skinning.h"

#include <cmath>
#include <cstddef>

namespace Raven
{
namespace
{

math::Vec3 TransformPosition(const math::Mat4& matrix, const math::Vec3& position)
{
    const math::Vec4 transformed = matrix * math::Vec4{ position.x, position.y, position.z, 1.0f };
    return { transformed.x, transformed.y, transformed.z };
}

float MaxAbsDifference(const math::Mat4& a, const math::Mat4& b)
{
    float maxDifference = 0.0f;

    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            const float difference = std::fabs(a[row][column] - b[row][column]);
            if (difference > maxDifference)
            {
                maxDifference = difference;
            }
        }
    }

    return maxDifference;
}

bool TryInvertAffineTransform(
    const math::Mat4& matrix,
    math::Mat4& outInverse,
    std::string* pErrorMessage)
{
    constexpr float AffineTolerance = 1.0e-5f;
    constexpr float DeterminantTolerance = 1.0e-8f;

    // Skinningの基準空間補正はScene Node由来のAffine Transformだけを対象にします。
    // Perspective成分が混ざった行列をSkinningへ通すことは座標空間の契約違反なので拒否します。
    if (std::fabs(matrix[3][0]) > AffineTolerance
        || std::fabs(matrix[3][1]) > AffineTolerance
        || std::fabs(matrix[3][2]) > AffineTolerance
        || std::fabs(matrix[3][3] - 1.0f) > AffineTolerance)
    {
        if (pErrorMessage != nullptr)
        {
            *pErrorMessage = "Bind Space差分行列がAffine Transformではありません";
        }
        return false;
    }

    const float a00 = matrix[0][0];
    const float a01 = matrix[0][1];
    const float a02 = matrix[0][2];
    const float a10 = matrix[1][0];
    const float a11 = matrix[1][1];
    const float a12 = matrix[1][2];
    const float a20 = matrix[2][0];
    const float a21 = matrix[2][1];
    const float a22 = matrix[2][2];

    const float determinant =
        a00 * (a11 * a22 - a12 * a21)
        - a01 * (a10 * a22 - a12 * a20)
        + a02 * (a10 * a21 - a11 * a20);

    if (std::isfinite(determinant) == false
        || std::fabs(determinant) <= DeterminantTolerance)
    {
        if (pErrorMessage != nullptr)
        {
            *pErrorMessage =
                "Bind Space差分行列を逆行列化できません。determinant="
                + std::to_string(determinant);
        }
        return false;
    }

    const float inverseDeterminant = 1.0f / determinant;

    const float i00 = (a11 * a22 - a12 * a21) * inverseDeterminant;
    const float i01 = (a02 * a21 - a01 * a22) * inverseDeterminant;
    const float i02 = (a01 * a12 - a02 * a11) * inverseDeterminant;
    const float i10 = (a12 * a20 - a10 * a22) * inverseDeterminant;
    const float i11 = (a00 * a22 - a02 * a20) * inverseDeterminant;
    const float i12 = (a02 * a10 - a00 * a12) * inverseDeterminant;
    const float i20 = (a10 * a21 - a11 * a20) * inverseDeterminant;
    const float i21 = (a01 * a20 - a00 * a21) * inverseDeterminant;
    const float i22 = (a00 * a11 - a01 * a10) * inverseDeterminant;

    const float tx = matrix[0][3];
    const float ty = matrix[1][3];
    const float tz = matrix[2][3];

    // Affine Transform M=[A t; 0 1] の逆行列は [A^-1 -A^-1*t; 0 1] です。
    outInverse = math::Mat4{
        i00, i01, i02, -(i00 * tx + i01 * ty + i02 * tz),
        i10, i11, i12, -(i10 * tx + i11 * ty + i12 * tz),
        i20, i21, i22, -(i20 * tx + i21 * ty + i22 * tz),
        0.0f, 0.0f, 0.0f, 1.0f
    };

    return true;
}

} // namespace

bool TryBuildBindSpaceCorrection(
    const Skeleton& skeleton,
    const SkeletonPose& bindPose,
    math::Mat4& outCorrection,
    std::string* pErrorMessage)
{
    if (pErrorMessage != nullptr)
    {
        pErrorMessage->clear();
    }

    if (skeleton.GetBoneCount() == 0u)
    {
        if (pErrorMessage != nullptr)
        {
            *pErrorMessage = "SkeletonのBone数が0です";
        }
        return false;
    }

    if (bindPose.GetBoneCount() != skeleton.GetBoneCount())
    {
        if (pErrorMessage != nullptr)
        {
            *pErrorMessage = "Bind PoseとSkeletonのBone数が一致しません";
        }
        return false;
    }

    // ========================================================================
    // Bind Space correction derivation
    // ========================================================================
    // Raven SkeletonのBindGlobalはRoot Bone外側のScene Node Transformを含みません。
    // glTFのinverseBindMatricesはMesh Bind Space -> Joint Space変換なので、Bind Poseでは
    // 各Boneについて次の積が同一の「Skeleton Parent Space -> Mesh Bind Space差」になります。
    //
    //   B = BindSkeletonGlobal * InverseBind
    //
    // Human.glbのようにArmature NodeがRoot Joint外側にある場合、BはIdentityではありません。
    // しかし全Boneで同じBになるため、その逆行列をSkinning Matrix左側へ掛ければ
    // Mesh Local Spaceへ正しく戻せます。
    const Bone& firstBone = skeleton.GetBone(0u);
    const math::Mat4 bindSpaceDifference =
        bindPose.GetGlobalTransform(0u) * firstBone.InverseBindMatrix;

    // glTFのNode TRSはfloatで保持され、Quaternion正規化と親子行列積をBone階層分だけ
    // 積み重ねます。一方inverseBindMatricesもexport済みfloat値なので、深い指Boneなどでは
    // 同一の理論値でも1e-4を僅かに越える丸め差が発生します。
    //
    // ここは「全Boneが同一基準空間に属するか」の構造検証なので5e-4まで許容します。
    // 実際の安全性はSkinnedMeshRuntime::VerifyBindPoseGeometry()が頂点位置を1e-4で
    // 再検証するため、形状へ影響する不整合をこの緩和だけで通すことはありません。
    constexpr float BindSpaceTolerance = 5.0e-4f;

    for (BoneIndex boneIndex = 1u;
         boneIndex < static_cast<BoneIndex>(skeleton.GetBoneCount());
         ++boneIndex)
    {
        const Bone& bone = skeleton.GetBone(boneIndex);
        const math::Mat4 currentDifference =
            bindPose.GetGlobalTransform(boneIndex) * bone.InverseBindMatrix;

        const float maxDifference = MaxAbsDifference(currentDifference, bindSpaceDifference);
        if (maxDifference > BindSpaceTolerance)
        {
            if (pErrorMessage != nullptr)
            {
                *pErrorMessage =
                    "BoneごとのBind Space差分が一致しません。bone="
                    + bone.Name
                    + ", index=" + std::to_string(boneIndex)
                    + ", maxDifference=" + std::to_string(maxDifference)
                    + ", tolerance=" + std::to_string(BindSpaceTolerance);
            }
            return false;
        }
    }

    return TryInvertAffineTransform(bindSpaceDifference, outCorrection, pErrorMessage);
}


bool BuildSkinningMatrices(
    const Skeleton& skeleton,
    const SkeletonPose& pose,
    std::vector<math::Mat4>& outSkinningMatrices)
{
    const std::size_t boneCount = skeleton.GetBoneCount();

    // PoseとSkeletonはBone数が一致していなければ対応関係を定義できません。
    if (pose.GetBoneCount() != boneCount)
    {
        outSkinningMatrices.clear();
        return false;
    }

    outSkinningMatrices.resize(boneCount, math::Mat4::Identity());

    for (BoneIndex i = 0; i < static_cast<BoneIndex>(boneCount); ++i)
    {
        const Bone& bone = skeleton.GetBone(i);

        // ====================================================================
        // Linear Blend Skinning matrix - Skeleton基準空間
        // ====================================================================
        // InverseBindでBind PositionをBone Bind Spaceへ戻し、その後CurrentGlobalで
        // 現在PoseのSkeleton基準空間へ運びます。
        //
        // Raven内でSkeleton基準空間とMesh Local Spaceが一致する通常ケースでは、
        // この行列をそのままSkinningへ使用できます。
        // glTFのようにRoot Joint外側にScene Node Transformが存在し、両空間が異なる場合は、
        // SkeletalMeshDeformerがBind Poseから復元した基準空間補正を左から追加します。
        //
        // column-vector方式なので、この関数が返す基本式は以下です。
        //   M_skeletonSkin = M_currentGlobal * M_inverseBind
        outSkinningMatrices[static_cast<std::size_t>(i)] =
            pose.GetGlobalTransform(i) * bone.InverseBindMatrix;
    }

    return true;
}

bool EvaluateSkinnedPositions(
    const Skeleton& skeleton,
    const SkinnedMeshData& meshData,
    std::span<const math::Mat4> skinningMatrices,
    std::span<math::Vec3> outPositions)
{
    // 全入力を検証してから書き込むため、サイズ・Bone・Weight不正時には出力が残ります。
    if (meshData.Validate(skeleton) == false
        || skinningMatrices.size() != skeleton.GetBoneCount()
        || outPositions.size() != meshData.GetVertexCount())
    {
        return false;
    }

    const auto& bindPositions = meshData.GetBindPositions();
    const auto& skinWeights = meshData.GetSkinWeights();
    for (std::size_t vertexIndex = 0; vertexIndex < bindPositions.size(); ++vertexIndex)
    {
        const math::Vec3& bindPosition = bindPositions[vertexIndex];
        const SkinWeight& skinWeight = skinWeights[vertexIndex];
        math::Vec3 deformedPosition{};

        // 旧Deformerと同じInfluence順、同じ演算の順序でBind Positionから毎回計算します。
        for (std::size_t influenceIndex = 0; influenceIndex < MaxBoneInfluences; ++influenceIndex)
        {
            const float weight = skinWeight.Weights[influenceIndex];
            if (weight <= 0.0f)
            {
                continue;
            }

            const BoneIndex boneIndex = skinWeight.BoneIndices[influenceIndex];
            deformedPosition += TransformPosition(
                skinningMatrices[static_cast<std::size_t>(boneIndex)], bindPosition) * weight;
        }

        outPositions[vertexIndex] = deformedPosition;
    }

    return true;
}

bool AreSkinningMatricesIdentity(
    const std::vector<math::Mat4>& skinningMatrices,
    float tolerance)
{
    const math::Mat4 identity = math::Mat4::Identity();

    for (const math::Mat4& matrix : skinningMatrices)
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                if (std::fabs(matrix[row][column] - identity[row][column]) > tolerance)
                {
                    return false;
                }
            }
        }
    }

    return true;
}

} // namespace Raven
