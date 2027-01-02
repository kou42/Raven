#include "Raven/Animation/Tests/AnimationSystemSelfTests.h"

// 戻り値のTransformPoseが、この公開ヘッダー単独で完全型になることも確認します。
#include "Raven/Animation/AnimationSystem.h"
#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"
#include "Raven/Animation/Skeleton.h"
#include "Raven/Animation/Skinning.h"
#include "Raven/Animation/AnimationSignalBake.h"
#include "Raven/Animation/MotionMatcher.h"
#include "Raven/Animation/MotionQueryBuilder.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace Raven::tests
{
namespace
{

void Check(bool isValid, const char* pMessage)
{
    // Releaseでも評価式を消さず、失敗箇所を実行ログで特定できるようにします。
    if (isValid == false)
    {
        std::fprintf(stderr, "AnimationSystem self-test failed: %s\n", pMessage);
        std::abort();
    }
}

bool Near(float actual, float expected)
{
    return std::abs(actual - expected) <= 1.0e-4f;
}

void CheckPose(const TransformPose& actual, const TransformPose& expected)
{
    Check(Near(actual.Position.x, expected.Position.x), "position X");
    Check(Near(actual.Position.y, expected.Position.y), "position Y");
    Check(Near(actual.Position.z, expected.Position.z), "position Z");
    Check(Near(actual.Scale.x, expected.Scale.x), "scale X");
    Check(Near(actual.Scale.y, expected.Scale.y), "scale Y");
    Check(Near(actual.Scale.z, expected.Scale.z), "scale Z");

    // qと-qは同じ回転なので、符号ではなく正規化Quaternionの内積で比較します。
    const float dot = math::Quat::Dot(actual.Rotation.Normalized(), expected.Rotation.Normalized());
    Check(Near(std::abs(dot), 1.0f), "rotation");
}

std::shared_ptr<AnimationClip> MakeClip(float offset = 0.0f)
{
    auto clip = std::make_shared<AnimationClip>(2.0f);
    auto& track = clip->GetTransformTrack();
    track.PositionKeys = {
        { 0.0f, math::Vec3(offset, 1.0f, 2.0f) },
        { 2.0f, math::Vec3(offset + 8.0f, 5.0f, 6.0f) }
    };
    track.RotationKeys = {
        { 0.0f, math::Quat::Identity() },
        { 2.0f, math::Quat::FromEulerXYZ(0.2f, 0.4f, 0.6f) }
    };
    track.ScaleKeys = {
        { 0.0f, math::Vec3(1.0f, 1.0f, 1.0f) },
        { 2.0f, math::Vec3(2.0f, 3.0f, 4.0f) }
    };
    return clip;
}

void TestAnimatorAndPoseValue()
{
    // A01/A04: 1回分の時刻進行と、返却Poseが次の更新で変化しないことを検証。
    auto clip = MakeClip();
    Animator animator;
    animator.Play(clip);

    const TransformPose first = AnimationSystem::Update(animator, 0.25f);
    Check(Near(animator.GetCurrentTime(), 0.25f), "single animator step");
    Check(Near(first.Position.x, 1.0f), "linear interpolation");
    CheckPose(first, clip->Sample(0.25f));

    const TransformPose second = AnimationSystem::Update(animator, 0.25f);
    Check(Near(animator.GetCurrentTime(), 0.5f), "second animator step");
    CheckPose(second, clip->Sample(0.5f));
    CheckPose(first, clip->Sample(0.25f));
}

void TestStateMachineSingleUpdate()
{
    // A02: StateMachineは内部でAnimatorを進めるため、Systemから二重更新しない。
    auto clip = MakeClip();
    Animator animator;
    AnimatorStateMachine stateMachine(animator);
    Check(stateMachine.AddState("Idle", clip), "register idle");
    Check(stateMachine.SetInitialState("Idle"), "initial idle");

    const TransformPose pose = AnimationSystem::Update(stateMachine, 0.25f);
    Check(Near(animator.GetCurrentTime(), 0.25f), "single state machine step");
    CheckPose(pose, clip->Sample(0.25f));
}

void ConfigureTransition(
    AnimatorStateMachine& stateMachine,
    const std::shared_ptr<AnimationClip>& source,
    const std::shared_ptr<AnimationClip>& target)
{
    Check(stateMachine.AddState("Source", source), "register source");
    Check(stateMachine.AddState("Target", target), "register target");
    Check(stateMachine.AddBoolParameter("Move", false), "register parameter");

    AnimatorTransition transition{};
    transition.FromState = "Source";
    transition.ToState = "Target";
    transition.CrossFadeDuration = 0.5f;
    transition.Conditions = { { "Move", AnimatorConditionOperator::Equal, true } };
    Check(stateMachine.AddTransition(transition), "register transition");
    Check(stateMachine.SetInitialState("Source"), "initial source");
}

void TestStateMachineTransition()
{
    // A03: 既存の直接呼び出しを比較基準とし、Parameter/遷移/CrossFadeを照合。
    const auto source = MakeClip();
    const auto target = MakeClip(10.0f);
    Animator animator;
    Animator reference;
    AnimatorStateMachine stateMachine(animator);
    AnimatorStateMachine referenceMachine(reference);
    ConfigureTransition(stateMachine, source, target);
    ConfigureTransition(referenceMachine, source, target);

    for (int step = 0; step < 6; ++step)
    {
        if (step == 1)
        {
            Check(stateMachine.SetBool("Move", true), "set parameter");
            Check(referenceMachine.SetBool("Move", true), "set reference parameter");
        }

        const TransformPose pose = AnimationSystem::Update(stateMachine, 0.125f);
        referenceMachine.Update(0.125f);
        CheckPose(pose, reference.GetCurrentPose());
        Check(Near(animator.GetCurrentTime(), reference.GetCurrentTime()), "transition time");
        Check(animator.IsCrossFading() == reference.IsCrossFading(), "fade state");
        Check(Near(animator.GetCrossFadeWeight(), reference.GetCrossFadeWeight()), "fade weight");
        Check(stateMachine.GetCurrentStateName() == referenceMachine.GetCurrentStateName(), "current state");
        Check(stateMachine.GetPendingStateName() == referenceMachine.GetPendingStateName(), "pending state");
        if (step == 1)
        {
            Check(animator.IsCrossFading(), "fade started");
            Check(stateMachine.GetPendingStateName() == "Target", "target pending");
        }
    }
    Check(stateMachine.GetCurrentStateName() == "Target", "transition completed");
    Check(animator.IsCrossFading() == false, "fade completed");
}

void CompareAnimatorStep(Animator& animator, Animator& reference, float deltaTime)
{
    const TransformPose pose = AnimationSystem::Update(animator, deltaTime);
    reference.Update(deltaTime);
    CheckPose(pose, reference.GetCurrentPose());
    Check(Near(animator.GetCurrentTime(), reference.GetCurrentTime()), "edge time");
    Check(animator.IsPlaying() == reference.IsPlaying(), "playing");
    Check(animator.IsPaused() == reference.IsPaused(), "paused");
    Check(animator.IsFinished() == reference.IsFinished(), "finished");
}

void TestPlaybackEdges()
{
    // A05: dt=0、Pause/Stop、非Loop終端、Loop境界は既存Animatorと同じ挙動。
    const auto clip = MakeClip();
    Animator animator;
    Animator reference;
    animator.SetLoop(false);
    reference.SetLoop(false);
    animator.Play(clip);
    reference.Play(clip);
    CompareAnimatorStep(animator, reference, 0.0f);
    CompareAnimatorStep(animator, reference, 0.25f);
    animator.Pause();
    reference.Pause();
    CompareAnimatorStep(animator, reference, 0.5f);
    Check(Near(animator.GetCurrentTime(), 0.25f), "pause holds time");
    animator.Resume();
    reference.Resume();
    CompareAnimatorStep(animator, reference, 3.0f);
    Check(animator.IsFinished(), "non-loop finished");
    Check(Near(animator.GetCurrentTime(), 2.0f), "non-loop endpoint");
    animator.Stop();
    reference.Stop();
    CompareAnimatorStep(animator, reference, 0.5f);
    Check(Near(animator.GetCurrentTime(), 0.0f), "stop holds time");

    animator.SetLoop(true);
    reference.SetLoop(true);
    animator.Play(clip);
    reference.Play(clip);
    CompareAnimatorStep(animator, reference, 2.25f);
    Check(Near(animator.GetCurrentTime(), 0.25f), "loop wrap");
}

void TestSharedClip()
{
    // A06: Clip共有は再生状態の共有を意味しない。
    const auto clip = MakeClip();
    Animator first;
    Animator second;
    first.Play(clip);
    second.Play(clip);

    const TransformPose initial = second.GetCurrentPose();
    AnimationSystem::Update(first, 0.25f);
    Check(Near(first.GetCurrentTime(), 0.25f), "first animator time");
    Check(Near(second.GetCurrentTime(), 0.0f), "other animator untouched");
    CheckPose(second.GetCurrentPose(), initial);
}

void TestBatchEvaluation()
{
    // ANS05: 混在・共有Clip・異なるdt・停止・遷移・BlendTreeを、単体Updateの結果と照合。
    const auto clip = MakeClip();
    const auto other = MakeClip(10.0f);
    auto tree = std::make_shared<BlendTree1D>();
    Check(tree->AddChild(0.0f, clip), "batch blend child 0");
    Check(tree->AddChild(1.0f, other), "batch blend child 1");

    Animator playing;
    Animator playingReference;
    Animator paused;
    Animator pausedReference;
    Animator stopped;
    Animator stoppedReference;
    Animator blended;
    Animator blendedReference;
    Animator driven;
    Animator drivenReference;
    AnimatorStateMachine machine(driven);
    AnimatorStateMachine machineReference(drivenReference);
    for (Animator* pAnimator : { &playing, &playingReference, &paused, &pausedReference, &stopped, &stoppedReference })
    {
        pAnimator->Play(clip);
    }
    paused.Pause();
    pausedReference.Pause();
    stopped.Stop();
    stoppedReference.Stop();
    blended.PlayBlendTree(tree, 0.5f);
    blendedReference.PlayBlendTree(tree, 0.5f);
    ConfigureTransition(machine, clip, other);
    ConfigureTransition(machineReference, clip, other);

    for (int step = 0; step < 6; ++step)
    {
        if (step == 1)
        {
            Check(machine.SetBool("Move", true), "batch set parameter");
            Check(machineReference.SetBool("Move", true), "batch set reference parameter");
        }

        const std::vector<AnimationUpdateTarget> targets = {
            { &playing, nullptr, 0.25f },
            { nullptr, &machine, 0.125f },
            { &paused, nullptr, 0.5f },
            { &blended, nullptr, 0.0625f },
            { &stopped, nullptr, 0.25f }
        };
        std::vector<TransformPose> poses(targets.size());
        const AnimationBatchResult result = AnimationSystem::TryUpdateBatch(targets, poses);
        Check(result.Status == AnimationBatchStatus::Success, "mixed batch status");

        CheckPose(poses[0], AnimationSystem::Update(playingReference, 0.25f));
        CheckPose(poses[1], AnimationSystem::Update(machineReference, 0.125f));
        CheckPose(poses[2], AnimationSystem::Update(pausedReference, 0.5f));
        CheckPose(poses[3], AnimationSystem::Update(blendedReference, 0.0625f));
        CheckPose(poses[4], AnimationSystem::Update(stoppedReference, 0.25f));
        Check(Near(playing.GetCurrentTime(), playingReference.GetCurrentTime()), "batch animator time");
        Check(Near(driven.GetCurrentTime(), drivenReference.GetCurrentTime()), "batch machine time");
        Check(Near(paused.GetCurrentTime(), 0.0f), "batch paused time");
        Check(Near(blended.GetCurrentTime(), blendedReference.GetCurrentTime()), "batch blend time");
        Check(Near(stopped.GetCurrentTime(), 0.0f), "batch stopped time");
        Check(driven.IsCrossFading() == drivenReference.IsCrossFading(), "batch fade state");
        Check(machine.GetCurrentStateName() == machineReference.GetCurrentStateName(), "batch current state");
    }
    Check(machine.GetCurrentStateName() == "Target", "batch transition completed");

    // 空と1件の境界です。
    Check(AnimationSystem::TryUpdateBatch({}, {}).Status == AnimationBatchStatus::Success, "empty batch");
    const AnimationUpdateTarget single{ &playing, nullptr, 0.25f };
    TransformPose singlePose;
    Check(AnimationSystem::TryUpdateBatch({ &single, 1 }, { &singlePose, 1 }).Status == AnimationBatchStatus::Success,
        "single batch");
    CheckPose(singlePose, AnimationSystem::Update(playingReference, 0.25f));
}

void TestBatchRejection()
{
    // ANS05: 拒否時は、問題のない先頭の対象も含めて時間と出力を変更しない。
    const auto clip = MakeClip();
    Animator first;
    Animator second;
    Animator driven;
    first.Play(clip);
    second.Play(clip);
    AnimatorStateMachine machine(driven);
    AnimatorStateMachine sharedMachine(driven);
    Check(machine.AddState("Idle", clip), "rejection state");
    Check(machine.SetInitialState("Idle"), "rejection initial state");

    const auto checkRejected = [&](
        const std::vector<AnimationUpdateTarget>& targets,
        std::size_t outputCount,
        AnimationBatchStatus expectedStatus,
        std::size_t expectedIndex)
    {
        TransformPose marker;
        marker.Position = math::Vec3(-1.0f, -2.0f, -3.0f);
        std::vector<TransformPose> poses(outputCount, marker);
        const AnimationBatchResult result = AnimationSystem::TryUpdateBatch(targets, poses);
        Check(result.Status == expectedStatus, "rejection status");
        Check(result.TargetIndex == expectedIndex, "rejection index");
        for (const TransformPose& pose : poses)
        {
            CheckPose(pose, marker);
        }
        Check(Near(first.GetCurrentTime(), 0.0f), "rejected first time");
        Check(Near(second.GetCurrentTime(), 0.0f), "rejected second time");
        Check(Near(driven.GetCurrentTime(), 0.0f), "rejected machine time");
    };

    const AnimationUpdateTarget valid{ &first, nullptr, 0.25f };
    const AnimationUpdateTarget viaMachine{ nullptr, &machine, 0.25f };
    checkRejected({ valid }, 0, AnimationBatchStatus::SizeMismatch, 0);
    checkRejected({ valid }, 2, AnimationBatchStatus::SizeMismatch, 0);
    checkRejected({}, 1, AnimationBatchStatus::SizeMismatch, 0);
    checkRejected({ valid, {} }, 2, AnimationBatchStatus::InvalidTarget, 1);
    checkRejected({ valid, { &second, &machine, 0.25f } }, 2, AnimationBatchStatus::InvalidTarget, 1);
    checkRejected({ valid, { &second, nullptr, 0.25f }, valid }, 3, AnimationBatchStatus::DuplicateAnimator, 2);
    checkRejected({ valid, viaMachine, viaMachine }, 3, AnimationBatchStatus::DuplicateAnimator, 2);

    // StateMachineと直接指定、または別々のStateMachineが、同じAnimatorを更新する場合です。
    checkRejected({ valid, viaMachine, { &driven, nullptr, 0.25f } }, 3, AnimationBatchStatus::DuplicateAnimator, 2);
    checkRejected({ valid, viaMachine, { nullptr, &sharedMachine, 0.25f } }, 3,
        AnimationBatchStatus::DuplicateAnimator, 2);

    // 複数の重複があっても、アドレスの並びに関係なく最初に重複した入力番号を返します。
    const AnimationUpdateTarget another{ &second, nullptr, 0.25f };
    checkRejected({ valid, another, another, valid }, 4, AnimationBatchStatus::DuplicateAnimator, 2);
    checkRejected({ another, valid, valid, another }, 4, AnimationBatchStatus::DuplicateAnimator, 2);
}

void TestSkeletonBlendTree()
{
    // A07: 同一SkeletonとBlendTreeを使い、既存Animator直接更新と比較します。
    Skeleton skeleton;
    Bone root{};
    root.Name = "Root";
    const BoneIndex rootIndex = skeleton.AddBone(root);
    Check(rootIndex != InvalidBoneIndex, "root bone");

    auto first = MakeClip();
    auto second = MakeClip(10.0f);
    BoneAnimationTrack track{};
    track.Bone = rootIndex;
    track.Transform.PositionKeys = {
        { 0.0f, math::Vec3(0, 0, 0) },
        { 2.0f, math::Vec3(8, 0, 0) }
    };
    Check(first->AddBoneTrack(track), "first bone track");
    track.Transform.PositionKeys = {
        { 0.0f, math::Vec3(10, 0, 0) },
        { 2.0f, math::Vec3(18, 0, 0) }
    };
    Check(second->AddBoneTrack(track), "second bone track");

    auto tree = std::make_shared<BlendTree1D>();
    Check(tree->AddChild(0.0f, first), "first blend child");
    Check(tree->AddChild(2.0f, second), "second blend child");
    Animator animator;
    Animator reference;
    animator.SetSkeleton(&skeleton);
    reference.SetSkeleton(&skeleton);
    animator.PlayBlendTree(tree, 1.0f);
    reference.PlayBlendTree(tree, 1.0f);

    for (int step = 0; step < 4; ++step)
    {
        CompareAnimatorStep(animator, reference, 0.25f);
        const auto& pose = animator.GetCurrentSkeletonPose();
        const auto& expected = reference.GetCurrentSkeletonPose();
        Check(pose.GetBoneCount() == 1, "bone pose count");
        const auto& local = pose.GetLocalTransform(rootIndex);
        const auto& expectedLocal = expected.GetLocalTransform(rootIndex);
        CheckPose({ local.Translation, local.Rotation, local.Scale },
            { expectedLocal.Translation, expectedLocal.Rotation, expectedLocal.Scale });
        const float expectedX = 6.0f + static_cast<float>(step);
        Check(Near(local.Translation.x, expectedX), "blended bone position");
        Check(Near(animator.GetCurrentPose().Position.x, expectedX), "blended root position");
        const auto& global = pose.GetGlobalTransform(rootIndex);
        const auto& expectedGlobal = expected.GetGlobalTransform(rootIndex);
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                Check(Near(global.m[row][column], expectedGlobal.m[row][column]), "bone global matrix");
            }
        }
    }
}

void TestIndependentSkinning()
{
    Skeleton skeleton;
    Bone root{};
    root.Name = "Root";
    root.BindLocalTransform.Translation = {2, 0, 0};
    const BoneIndex rootIndex = skeleton.AddBoneWithInverseBindMatrix(
        root, math::Mat4::Translation({-7, 0, 0}));
    Check(rootIndex != InvalidBoneIndex, "skin root");
    Bone child{};
    child.Name = "Child";
    child.Parent = rootIndex;
    child.BindLocalTransform.Translation = {1, 0, 0};
    const BoneIndex childIndex = skeleton.AddBoneWithInverseBindMatrix(
        child, math::Mat4::Translation({-8, 0, 0}));
    Check(childIndex != InvalidBoneIndex, "skin child");

    SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    math::Mat4 correction{};
    std::string error;
    Check(TryBuildBindSpaceCorrection(skeleton, pose, correction, &error), "bind correction");
    Check(Near(correction[0][3], 5.0f), "external bind correction");
    Check(error.empty(), "bind correction diagnosis");

    SkinWeight mixed{};
    Check(mixed.AddInfluence(rootIndex, 0.25f), "root influence");
    Check(mixed.AddInfluence(childIndex, 0.75f), "child influence");
    SkinnedMeshData data({{1, 2, 3}}, {mixed});
    std::vector<math::Mat4> matrices;
    std::vector<math::Vec3> positions(1);
    Check(BuildSkinningMatrices(skeleton, pose, matrices), "bind matrices");
    for (auto& matrix : matrices)
    {
        matrix = correction * matrix;
    }
    Check(AreSkinningMatricesIdentity(matrices), "corrected bind identity");
    Check(EvaluateSkinnedPositions(skeleton, data, matrices, positions), "skin bind");
    Check(Near(positions[0].x, 1.0f), "bind position");

    BoneTransform local = pose.GetLocalTransform(childIndex);
    local.Translation.x += 4.0f;
    Check(pose.SetLocalTransform(childIndex, local), "child move");
    Check(pose.UpdateGlobalTransforms(skeleton), "global pose");
    Check(BuildSkinningMatrices(skeleton, pose, matrices), "animated matrices");
    for (auto& matrix : matrices)
    {
        matrix = correction * matrix;
    }
    Check(EvaluateSkinnedPositions(skeleton, data, matrices, positions), "skin animated");
    Check(Near(positions[0].x, 4.0f), "weighted x");
    Check(Near(positions[0].y, 2.0f), "weighted y");
    Check(Near(positions[0].z, 3.0f), "weighted z");
    Check(EvaluateSkinnedPositions(skeleton, data, matrices, positions), "skin repeat");
    Check(Near(positions[0].x, 4.0f), "no accumulated deformation");

    positions[0] = {99, 98, 97};
    Check(EvaluateSkinnedPositions(skeleton, data, {}, positions) == false, "matrix count");
    Check(EvaluateSkinnedPositions(skeleton, data, matrices, {}) == false, "output count");
    SkinWeight invalid{};
    Check(invalid.AddInfluence(99, 1.0f), "invalid bone fixture");
    SkinnedMeshData invalidData({{1, 2, 3}}, {invalid});
    Check(EvaluateSkinnedPositions(skeleton, invalidData, matrices, positions) == false, "invalid bone");
    Check(Near(positions[0].x, 99.0f), "failure preserves output");
    const Skeleton empty;
    math::Mat4 sentinel = math::Mat4::Identity();
    Check(TryBuildBindSpaceCorrection(empty, pose, sentinel, &error) == false, "empty skeleton");
    Check(AreSkinningMatricesIdentity({sentinel}), "failure preserves correction");
}

void TestIndependentSignalBake()
{
    AnimationClip clip(1.0f);
    clip.GetTransformTrack().PositionKeys = {{0.0f, {2, 3, 4}}, {1.0f, {2, 3, 4}}};
    AnimationSignalBakeConfig config{};
    const auto result = BakeAnimationPosition(clip, config);
    Check(result.m_Status == math::signal::SignalStatus::Success, "signal bake");
    Check(result.m_Value.GetTransformTrack().PositionKeys.GetKeyCount() == 31, "bake sample count");
    CheckPose(result.m_Value.Sample(0.5f), clip.Sample(0.5f));
}

void TestIndependentMotionMatching()
{
    Skeleton skeleton;
    Bone root{};
    root.Name = "Root";
    const BoneIndex rootIndex = skeleton.AddBone(root);
    Check(rootIndex != InvalidBoneIndex, "motion root");
    Bone child{};
    child.Name = "Child";
    child.Parent = rootIndex;
    const BoneIndex childIndex = skeleton.AddBone(child);
    Check(childIndex != InvalidBoneIndex, "motion child");

    auto clip = std::make_shared<AnimationClip>(1.0f);
    BoneAnimationTrack track{};
    track.Bone = childIndex;
    track.Transform.PositionKeys = {{0.0f, {1, 0, 0}}, {1.0f, {2, 0, 0}}};
    Check(clip->AddBoneTrack(track), "motion track");
    auto database = std::make_shared<MotionDatabase>();
    Check(database->AddClip(clip), "motion clip");
    Check(database->Build(10.0f), "motion database");
    MotionPoseFeatureConfig poseConfig{};
    poseConfig.RootBone = rootIndex;
    poseConfig.PoseBones = {childIndex};
    MotionTrajectoryFeatureConfig trajectoryConfig{};
    trajectoryConfig.RootBone = rootIndex;
    trajectoryConfig.FutureTimeOffsets = {0.1f, 0.2f};
    Check(database->BuildPoseFeatures(skeleton, poseConfig), "motion pose features");
    Check(database->BuildTrajectoryFeatures(skeleton, trajectoryConfig), "motion trajectory features");
    Check(database->BuildFeatureNormalization(), "motion normalization");

    SkeletonPose previous;
    SkeletonPose current;
    Check(clip->Sample(skeleton, 0.1f, previous), "motion previous");
    Check(clip->Sample(skeleton, 0.2f, current), "motion current");
    MotionSearchQuery query{};
    Check(MotionQueryBuilder::Build(skeleton, current, previous, 0.1f,
        poseConfig, trajectoryConfig, {}, query), "motion query");
    MotionSearchWeights weights{};
    Check(database->MakeNormalizedSearchWeights({}, weights), "motion weights");
    MotionSearchResult result{};
    Check(database->FindBestMatch(query, weights, result), "motion search");
    Check(result.IsValid(), "motion result");
    MotionMatcher matcher;
    matcher.SetDatabase(database);
    Check(matcher.SetNormalizedSearchWeights({}), "matcher weights");
    SkeletonPose output;
    Check(matcher.Update(skeleton, query, 0.0f, output), "matcher update");
    Check(matcher.HasSelection() && matcher.GetCurrentClipIndex() == 0, "matcher clip");
    Check(matcher.GetSelectedFrameIndex() == result.FrameIndex, "matcher search parity");
    Check(output.GetBoneCount() == skeleton.GetBoneCount(), "matcher pose");
}

} // namespace

void RunAnimationSystemSelfTests()
{
    TestAnimatorAndPoseValue();
    TestStateMachineSingleUpdate();
    TestStateMachineTransition();
    TestPlaybackEdges();
    TestSharedClip();
    TestBatchEvaluation();
    TestBatchRejection();
    TestSkeletonBlendTree();
    TestIndependentSkinning();
    TestIndependentSignalBake();
    TestIndependentMotionMatching();
}

} // namespace Raven::tests
