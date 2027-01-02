#pragma once

#include "Raven/Animation/AnimationClip.h"

namespace Raven
{

class Scene;
class Animator;
class AnimatorStateMachine;

// ============================================================================
// AnimationSystem
// ============================================================================
// AnimatorComponentを持つEntityを走査し、Animatorの再生結果をTransformへ反映する
// Scene/ECSとAnimation runtimeの橋渡しを担当します。
//
// AnimationClip / Animator側はSceneを知らないため、Animation単体の再利用性を維持しつつ、
// ECS固有の処理だけをこのSystemへ閉じ込められます。
// ANS01では独立した評価APIを導入し、Scene連携APIはANS02まで互換維持します。
class AnimationSystem
{
public:
    // Animatorを1回更新し、現在のPoseを独立した値として返します。
    static TransformPose Update(Animator& animator, float deltaTime);

    // StateMachineがAnimatorを内部更新するため、追加のAnimator更新は行いません。
    // 呼び出し中はStateMachineと紐づくAnimatorの生存が必要です。
    static TransformPose Update(AnimatorStateMachine& stateMachine, float deltaTime);

    // 既存Sceneとの互換API。ANS02でSceneAnimationSystemへ移管します。
    static void Update(Scene& scene, float deltaTime);
};

} // namespace Raven
