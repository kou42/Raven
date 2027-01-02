#include "Raven/Scene/SceneAnimationSystem.h"

#include "Raven/Animation/AnimationBatchExecutor.h"
#include "Raven/Animation/AnimationSystem.h"
#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Core/CPUProfiler.h"

#include <vector>

namespace Raven
{
namespace
{

// 評価結果の適用先です。SceneAnimationSystem::Updateの中だけで使い、フレームをまたいで保持しません。
// 収集から適用までComponentの追加・削除を行わないため、Component参照は有効なままです。
struct AnimationBinding
{
    Entity Target;
    const Animator* pPoseSource = nullptr;
    TransformComponent* pTransform = nullptr;
};

void ApplyPose(Scene& scene, const AnimationBinding& binding, const TransformPose& pose)
{
    TransformComponent sampled;
    sampled.Position = pose.Position;

    // Animation内部ではQuaternion + Slerpを正規表現にします。
    // Scene/Renderer側のTransformComponentは現時点でEuler角を保持しているため、
    // ECS境界でのみEuler XYZへ変換します。将来Transform自体をQuaternion化すれば
    // この変換は不要になり、AnimationからRendererまでQuaternionを維持できます。
    // Local opt-inではSceneと同じRx*Ry*Rzへ変換します。Legacy経路の既存出力は維持します。
    const bool local = scene.HasComponent<LocalTransformComponent>(binding.Target.GetIndex());
    sampled.Rotation = local == true ? ph::PhysicsEulerFromOrientation(pose.Rotation) : pose.Rotation.ToEulerXYZ();
    sampled.Scale = pose.Scale;
    if (local == true)
    {
        // TrackはLocal authoringです。Dynamicへは対象を集める際の所有権判定により一切書き込みません。
        if (scene.SetLocalTransform(binding.Target.GetHandle(), sampled) == false)
        {
            CPUProfiler::Get().AddCounter("Animation.Transform.RejectedInputs", 1.0);
        }
    }
    else
    {
        *binding.pTransform = sampled;
    }
}

// pExecutorがnullptrの場合は、JobSystemを使わずに逐次評価します。
void UpdateScene(Scene& scene, float deltaTime, AnimationBatchExecutor* pExecutor)
{
    // ========================================================================
    // ECS -> Animator -> Transform bridge
    // ========================================================================
    // AnimatorComponentとTransformComponentを同時に持つEntityだけを走査します。
    // Animator自身はScene/ECSを知らず、System側がPoseをTransformへ適用することで
    // Animation runtimeとSceneの依存方向を一方向に保ちます。
    //
    // まず対象だけを集めます。Physicsの所有権判定に使う値は、評価とPose適用では変わりません。
    std::vector<AnimationUpdateTarget> targets;
    std::vector<AnimationBinding> bindings;
    bool canBatch = true;
    for (auto [entity, animatorComponent, transform]
        : scene.View<AnimatorComponent, TransformComponent>())
    {
        if (animatorComponent.Enabled == false || animatorComponent.IsValid() == false)
        {
            continue;
        }

        // ====================================================================
        // Animation / Physics Transform ownership
        // ====================================================================
        // Dynamic BodyはPhysicsWorldがTransformの正規所有者です。
        // ここでAnimationがTransformを書き換えると、同一Frame内でPhysics結果と競合し、
        // jitterやteleportの原因になります。
        //
        // Static / Kinematicはゲーム側からTransformを与える用途があるためAnimationを許可します。
        // Skeletal Animationを導入した後は、Character root motionとPhysicsの関係を別途設計します。
        if (const auto* pRigidBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex()))
        {
            if (pRigidBody->Type == BodyType::Dynamic || pRigidBody->IsCenterOfMassBlocked()
                || pRigidBody->GetCenterOfMassMode() != ph::CenterOfMassMode::LegacyOrigin)
            {
                continue;
            }
        }

        Animator& animator = *animatorComponent.Instance;

        // StateMachineが設定されているEntityでは、Parameter/Transition評価とAnimator更新を
        // StateMachine側へ一本化します。ここでさらにAnimator::Update()を呼ぶと時間が
        // 1Frameに2回進むため、必ずどちらか片方だけを更新します。
        // StateMachineを持たない既存Entityは従来通りAnimator単体で再生できます。
        AnimationUpdateTarget target;
        target.DeltaTime = deltaTime;
        if (animatorComponent.StateMachine != nullptr)
        {
            target.pStateMachine = animatorComponent.StateMachine.get();

            // 一致しないInstance/StateMachineの参照も旧経路と同じ扱いにします。
            // 更新対象はStateMachine側、適用PoseはComponent.Instance側です。
            if (&target.pStateMachine->GetAnimator() != &animator)
            {
                canBatch = false;
            }
        }
        else
        {
            target.pAnimator = &animator;
        }

        targets.push_back(target);
        bindings.push_back({ entity, &animator, &transform });
    }

    // ========================================================================
    // 一括評価 -> 適用
    // ========================================================================
    // 全対象を評価し終えてから、走査した順にTransformへ反映します。
    if (canBatch == true)
    {
        std::vector<TransformPose> poses(targets.size());
        const AnimationBatchResult result = pExecutor != nullptr
            ? pExecutor->TryUpdateBatch(targets, poses).Batch
            : AnimationSystem::TryUpdateBatch(targets, poses);
        if (result.Status == AnimationBatchStatus::Success)
        {
            for (std::size_t index = 0; index < bindings.size(); ++index)
            {
                ApplyPose(scene, bindings[index], poses[index]);
            }
            return;
        }
    }

    // 複数EntityがAnimatorを共有する場合や、InstanceとStateMachineのAnimatorが異なる場合は、
    // 後の対象の更新が先の対象のPoseを変え得ます。全件を評価してから適用すると従来と結果が
    // 変わるため、1件ごとに評価と適用を行います。
    // TryUpdateBatchは拒否時に何も更新しないので、ここから更新しても時間は二重に進みません。
    for (std::size_t index = 0; index < bindings.size(); ++index)
    {
        AnimationSystem::Update(targets[index]);
        ApplyPose(scene, bindings[index], bindings[index].pPoseSource->GetCurrentPose());
    }
}

} // namespace

void SceneAnimationSystem::Update(Scene& scene, float deltaTime)
{
    UpdateScene(scene, deltaTime, nullptr);
}

void SceneAnimationSystem::Update(Scene& scene, float deltaTime, AnimationBatchExecutor& executor)
{
    UpdateScene(scene, deltaTime, &executor);
}

} // namespace Raven
