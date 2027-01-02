#pragma once

#include "Raven/Animation/AnimationClip.h"

#include <cstddef>
#include <span>

namespace Raven
{

class Animator;
class AnimatorStateMachine;

// Batch評価の対象1件です。所有権は移さず、Batch呼び出し中だけ参照します。
// pAnimatorとpStateMachineは、どちらか一方だけを設定します。
// StateMachineは内部でAnimatorを更新するため、両方の指定は二重更新の誤りとして拒否します。
struct AnimationUpdateTarget
{
    Animator* pAnimator = nullptr;
    AnimatorStateMachine* pStateMachine = nullptr;

    // 単位は秒です。値の扱いはAnimator / AnimatorStateMachineの既存の規則に従います。
    float DeltaTime = 0.0f;
};

enum class AnimationBatchStatus
{
    Success,
    // 対象数と出力数が異なります。
    SizeMismatch,
    // Animator / StateMachineが両方null、または両方設定されています。
    InvalidTarget,
    // 同じAnimatorを2件以上の対象が更新します。StateMachine経由の共有も含みます。
    DuplicateAnimator
};

struct AnimationBatchResult
{
    AnimationBatchStatus Status = AnimationBatchStatus::Success;

    // InvalidTarget / DuplicateAnimatorで、原因となった対象の番号です。
    // 重複では、同じAnimatorを先に指定した対象ではなく、後から重複した側を指します。
    std::size_t TargetIndex = 0;
};

// ============================================================================
// AnimationSystem
// ============================================================================
// Animator / AnimatorStateMachineの時間進行・Pose評価を共通化します。
// 呼び出し側が評価対象と適用先を決定するため、外部の実行環境からも利用できます。
class AnimationSystem
{
public:
    // Animatorを1回更新し、現在のPoseを独立した値として返します。
    static TransformPose Update(Animator& animator, float deltaTime);

    // StateMachineがAnimatorを内部更新するため、追加のAnimator更新は行いません。
    // 呼び出し中はStateMachineと紐づくAnimatorの生存が必要です。
    static TransformPose Update(AnimatorStateMachine& stateMachine, float deltaTime);

    // ValidateBatchで検査済みの対象1件を更新します。設定されている側へ一度だけ委譲します。
    static TransformPose Update(const AnimationUpdateTarget& target);

    // Batchの契約だけを検査し、対象を更新しません。評価順を自分で決める呼び出し側
    // （並列実行など）が、TryUpdateBatchと同じ条件で拒否するために使います。
    static AnimationBatchResult ValidateBatch(
        std::span<const AnimationUpdateTarget> targets,
        std::size_t outputCount);

    // 複数の対象を入力順に1回ずつ更新し、targets[i]のPoseをoutPoses[i]へ書きます。
    //
    // 対象数・参照・重複は更新前にすべて検査します。Success以外では、どの対象も出力も変更しません。
    // 空の入力は成功です。読み取り専用のAnimationClipは、複数の対象で共有できます。
    // 評価中に例外が発生した場合、それまでに更新した対象と出力は元へ戻しません。
    //
    // 呼び出し中は、対象・StateMachineが参照するAnimator・targets・outPosesを生存させ、
    // ほかから変更しないでください。targetsとoutPosesの領域は重ねられません。
    static AnimationBatchResult TryUpdateBatch(
        std::span<const AnimationUpdateTarget> targets,
        std::span<TransformPose> outPoses);
};

} // namespace Raven
