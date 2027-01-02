// Raven/Animation/Skinning.h
#pragma once

#include <span>
#include <string>
#include <vector>

#include "Raven/Animation/Skeleton.h"
#include "Raven/Animation/SkeletonPose.h"
#include "Raven/Animation/SkinnedMeshData.h"
#include "Raven/Math/MathMatrix.h"

namespace Raven
{

// Current Global PoseとInverse Bind Matrixから、各BoneのSkinning Matrixを構築します。
// Ravenのcolumn-vector規約では、Bind頂点pへ対して
//   p' = CurrentGlobal * InverseBind * p
// の順で作用します。
bool BuildSkinningMatrices(
    const Skeleton& skeleton,
    const SkeletonPose& pose,
    std::vector<math::Mat4>& outSkinningMatrices);

// 全Boneで共通するBind Space差分の逆行列を求めます。
// bindPoseはSkeletonのBind Poseを渡します。失敗時はoutCorrectionを変更しません。
bool TryBuildBindSpaceCorrection(
    const Skeleton& skeleton,
    const SkeletonPose& bindPose,
    math::Mat4& outCorrection,
    std::string* pErrorMessage = nullptr);

// 補正済みSkinning MatrixからBind Positionの線形Blendを評価します。
// 出力はVertex数と同じ長さを要求し、入力不正時は出力を変更しません。
// 入出力の領域を重ねず、呼び出し中は入力を変更しないでください。
bool EvaluateSkinnedPositions(
    const Skeleton& skeleton,
    const SkinnedMeshData& meshData,
    std::span<const math::Mat4> skinningMatrices,
    std::span<math::Vec3> outPositions);

// Bind Pose時のSkinning Matrixが全BoneでIdentityになることを確認するSelf Test用Helperです。
bool AreSkinningMatricesIdentity(
    const std::vector<math::Mat4>& skinningMatrices,
    float tolerance = 1.0e-4f);

} // namespace Raven
