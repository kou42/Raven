// Ravenの外部から、Raven::AnimationCPUだけを使う例です。
// Clip、Skeleton、Animator、StateMachine、一括評価、Skinning、Bake、Motion Matchingを順に使います。
#include "Raven/Animation/AnimationSignalBake.h"
#include "Raven/Animation/AnimationSystem.h"
#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"
#include "Raven/Animation/MotionMatcher.h"
#include "Raven/Animation/MotionQueryBuilder.h"
#include "Raven/Animation/Skeleton.h"
#include "Raven/Animation/Skinning.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace
{

bool Check(bool isValid, const char* pName)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAILED: %s\n", pName);
    }
    return isValid;
}

bool Near(float actual, float expected)
{
    return std::abs(actual - expected) <= 1.0e-4f;
}

// 親子2本のBoneです。Animatorは参照だけを保持するため、Animatorより長く生存させます。
struct Rig
{
    Raven::Skeleton Bones;
    Raven::BoneIndex Root = Raven::InvalidBoneIndex;
    Raven::BoneIndex Child = Raven::InvalidBoneIndex;
};

bool BuildRig(Rig& rig)
{
    Raven::Bone root{};
    root.Name = "Root";
    rig.Root = rig.Bones.AddBone(root);
    Raven::Bone child{};
    child.Name = "Child";
    child.Parent = rig.Root;
    rig.Child = rig.Bones.AddBone(child);
    return rig.Root != Raven::InvalidBoneIndex && rig.Child != Raven::InvalidBoneIndex;
}

// 1秒かけて、全体がX方向へ2、子Boneが1から2へ動くClipです。
std::shared_ptr<Raven::AnimationClip> BuildClip(const Rig& rig)
{
    auto clip = std::make_shared<Raven::AnimationClip>(1.0f);
    clip->GetTransformTrack().PositionKeys = {
        { 0.0f, Raven::math::Vec3(0.0f, 0.0f, 0.0f) },
        { 1.0f, Raven::math::Vec3(2.0f, 0.0f, 0.0f) }
    };
    Raven::BoneAnimationTrack track{};
    track.Bone = rig.Child;
    track.Transform.PositionKeys = {
        { 0.0f, Raven::math::Vec3(1.0f, 0.0f, 0.0f) },
        { 1.0f, Raven::math::Vec3(2.0f, 0.0f, 0.0f) }
    };
    if (clip->AddBoneTrack(track) == false)
    {
        return nullptr;
    }
    return clip;
}

bool RunPlayback(const Rig& rig, const std::shared_ptr<Raven::AnimationClip>& clip)
{
    Raven::Animator direct;
    direct.SetSkeleton(&rig.Bones);
    direct.Play(clip);
    Raven::Animator driven;
    Raven::AnimatorStateMachine machine(driven);
    bool isValid = Check(machine.AddState("Move", clip), "add state");
    isValid &= Check(machine.SetInitialState("Move"), "initial state");

    const std::array<Raven::AnimationUpdateTarget, 2> targets = {{
        { &direct, nullptr, 0.25f },
        { nullptr, &machine, 0.5f }
    }};
    std::array<Raven::TransformPose, 2> poses;
    const auto result = Raven::AnimationSystem::TryUpdateBatch(targets, poses);
    isValid &= Check(result.Status == Raven::AnimationBatchStatus::Success, "batch status");
    isValid &= Check(Near(poses[0].Position.x, 0.5f), "animator pose");
    isValid &= Check(Near(poses[1].Position.x, 1.0f), "state machine pose");

    // 子Boneだけを動かした姿勢を、子に100%追従する頂点へ適用します。
    std::vector<Raven::math::Mat4> matrices;
    isValid &= Check(Raven::BuildSkinningMatrices(
        rig.Bones, direct.GetCurrentSkeletonPose(), matrices), "skinning matrices");
    Raven::SkinWeight weight{};
    isValid &= Check(weight.AddInfluence(rig.Child, 1.0f), "skin weight");
    const Raven::SkinnedMeshData mesh({ { 0.0f, 3.0f, 0.0f } }, { weight });
    std::vector<Raven::math::Vec3> positions(1);
    isValid &= Check(Raven::EvaluateSkinnedPositions(rig.Bones, mesh, matrices, positions), "skinning");
    isValid &= Check(Near(positions[0].x, 1.25f) && Near(positions[0].y, 3.0f), "skinned position");
    return isValid;
}

bool RunBake()
{
    // BakeはBone TrackとProperty Trackを持たないClipだけを受け付けます。既定では120 Hzで読み、30 Hzのキーにします。
    Raven::AnimationClip clip(1.0f);
    clip.GetTransformTrack().PositionKeys = {
        { 0.0f, Raven::math::Vec3(2.0f, 3.0f, 4.0f) },
        { 1.0f, Raven::math::Vec3(2.0f, 3.0f, 4.0f) }
    };
    const auto baked = Raven::BakeAnimationPosition(clip, Raven::AnimationSignalBakeConfig{});
    bool isValid = Check(baked.m_Status == Raven::math::signal::SignalStatus::Success, "bake");
    isValid &= Check(baked.m_Value.GetTransformTrack().PositionKeys.GetKeyCount() == 31, "baked keys");
    isValid &= Check(Near(baked.m_Value.Sample(0.5f).Position.x, 2.0f), "baked pose");
    return isValid;
}

bool RunMotionMatching(const Rig& rig, const std::shared_ptr<Raven::AnimationClip>& clip)
{
    auto database = std::make_shared<Raven::MotionDatabase>();
    Raven::MotionPoseFeatureConfig poseConfig{};
    poseConfig.RootBone = rig.Root;
    poseConfig.PoseBones = { rig.Child };
    Raven::MotionTrajectoryFeatureConfig trajectoryConfig{};
    trajectoryConfig.RootBone = rig.Root;
    trajectoryConfig.FutureTimeOffsets = { 0.1f, 0.2f };
    bool isValid = Check(database->AddClip(clip) && database->Build(10.0f), "motion database");
    isValid &= Check(database->BuildPoseFeatures(rig.Bones, poseConfig)
        && database->BuildTrajectoryFeatures(rig.Bones, trajectoryConfig)
        && database->BuildFeatureNormalization(), "motion features");

    Raven::SkeletonPose previous;
    Raven::SkeletonPose current;
    isValid &= Check(clip->Sample(rig.Bones, 0.1f, previous)
        && clip->Sample(rig.Bones, 0.2f, current), "motion sample");
    Raven::MotionSearchQuery query{};
    isValid &= Check(Raven::MotionQueryBuilder::Build(
        rig.Bones, current, previous, 0.1f, poseConfig, trajectoryConfig, {}, query), "motion query");

    Raven::MotionMatcher matcher;
    matcher.SetDatabase(database);
    isValid &= Check(matcher.SetNormalizedSearchWeights({}), "motion weights");
    Raven::SkeletonPose output;
    isValid &= Check(matcher.Update(rig.Bones, query, 0.0f, output), "motion update");
    isValid &= Check(matcher.HasSelection() && output.GetBoneCount() == 2, "motion result");
    return isValid;
}

} // namespace

int main()
{
    Rig rig;
    if (Check(BuildRig(rig), "rig") == false)
    {
        return 1;
    }
    const auto clip = BuildClip(rig);
    if (Check(clip != nullptr, "clip") == false)
    {
        return 1;
    }

    bool isValid = RunPlayback(rig, clip);
    isValid &= RunBake();
    isValid &= RunMotionMatching(rig, clip);
    if (isValid == false)
    {
        return 1;
    }
    std::puts("RavenAnimation external consumer passed.");
    return 0;
}
