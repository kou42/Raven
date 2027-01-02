#include "Raven/Animation/AnimationSystem.h"

#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"

#include <algorithm>
#include <functional>
#include <vector>

namespace Raven
{
namespace
{

// 重複検査用に、実際に更新されるAnimatorと入力番号を対応付けます。
struct UpdatedAnimator
{
    const Animator* pAnimator = nullptr;
    std::size_t TargetIndex = 0;
};

} // namespace

TransformPose AnimationSystem::Update(Animator& animator, float deltaTime)
{
    animator.Update(deltaTime);

    return animator.GetCurrentPose();
}

TransformPose AnimationSystem::Update(AnimatorStateMachine& stateMachine, float deltaTime)
{
    stateMachine.Update(deltaTime);

    return stateMachine.GetAnimator().GetCurrentPose();
}

TransformPose AnimationSystem::Update(const AnimationUpdateTarget& target)
{
    return target.pStateMachine != nullptr
        ? Update(*target.pStateMachine, target.DeltaTime)
        : Update(*target.pAnimator, target.DeltaTime);
}

AnimationBatchResult AnimationSystem::ValidateBatch(
    std::span<const AnimationUpdateTarget> targets,
    std::size_t outputCount)
{
    if (targets.size() != outputCount)
    {
        return { AnimationBatchStatus::SizeMismatch, 0 };
    }

    std::vector<UpdatedAnimator> updatedAnimators;
    updatedAnimators.reserve(targets.size());

    for (std::size_t index = 0; index < targets.size(); ++index)
    {
        const AnimationUpdateTarget& target = targets[index];
        const bool hasAnimator = target.pAnimator != nullptr;
        const bool hasStateMachine = target.pStateMachine != nullptr;
        if (hasAnimator == hasStateMachine)
        {
            return { AnimationBatchStatus::InvalidTarget, index };
        }

        // StateMachineは所有していないAnimatorを更新するため、StateMachine自体ではなく
        // 更新先のAnimatorで比較します。これで異なるStateMachine間の共有も検出できます。
        const Animator* pUpdated = hasAnimator == true
            ? target.pAnimator
            : &target.pStateMachine->GetAnimator();
        updatedAnimators.push_back({ pUpdated, index });
    }

    // 総当たりを避けるため、更新先のアドレス順に並べて隣同士を比較します。
    // 同じAnimator内は入力順に並べ、後から重複した側を特定できるようにします。
    std::sort(
        updatedAnimators.begin(),
        updatedAnimators.end(),
        [](const UpdatedAnimator& left, const UpdatedAnimator& right)
        {
            if (left.pAnimator != right.pAnimator)
            {
                return std::less<const Animator*>{}(left.pAnimator, right.pAnimator);
            }
            return left.TargetIndex < right.TargetIndex;
        });

    // アドレスの並びは実行ごとに変わるため、複数の重複があっても最小の入力番号を返します。
    std::size_t duplicateIndex = targets.size();
    for (std::size_t index = 1; index < updatedAnimators.size(); ++index)
    {
        if (updatedAnimators[index - 1].pAnimator == updatedAnimators[index].pAnimator)
        {
            duplicateIndex = std::min(duplicateIndex, updatedAnimators[index].TargetIndex);
        }
    }

    if (duplicateIndex != targets.size())
    {
        return { AnimationBatchStatus::DuplicateAnimator, duplicateIndex };
    }

    return {};
}

AnimationBatchResult AnimationSystem::TryUpdateBatch(
    std::span<const AnimationUpdateTarget> targets,
    std::span<TransformPose> outPoses)
{
    // 検査用の領域確保もここで終えるため、確保に失敗した場合も対象は未更新のままです。
    const AnimationBatchResult validation = ValidateBatch(targets, outPoses.size());
    if (validation.Status != AnimationBatchStatus::Success)
    {
        return validation;
    }

    for (std::size_t index = 0; index < targets.size(); ++index)
    {
        outPoses[index] = Update(targets[index]);
    }

    return validation;
}

} // namespace Raven
