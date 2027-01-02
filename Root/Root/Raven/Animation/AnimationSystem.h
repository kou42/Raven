#pragma once

#include "Raven/Animation/AnimationClip.h"

namespace Raven
{

class Animator;
class AnimatorStateMachine;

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

};

} // namespace Raven
