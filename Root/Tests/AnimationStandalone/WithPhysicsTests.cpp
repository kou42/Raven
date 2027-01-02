#include "Raven/Animation/AnimationSystem.h"
#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <cmath>
#include <cstdio>
#include <memory>

// 2つのライブラリを同じ実行ファイルで使い、それぞれの計算が動くことを確認します。
int main()
{
    auto clip = std::make_shared<Raven::AnimationClip>(2.0f);
    clip->GetTransformTrack().PositionKeys = {
        { 0.0f, Raven::math::Vec3(0.0f, 1.0f, 0.0f) },
        { 2.0f, Raven::math::Vec3(8.0f, 1.0f, 0.0f) }
    };
    Raven::Animator animator;
    // StateMachineのNameTableが、両方のライブラリに含まれるHeapAllocatorを使います。
    Raven::AnimatorStateMachine machine(animator);
    if (machine.AddState("Move", clip) == false || machine.SetInitialState("Move") == false)
    {
        return 1;
    }

    Raven::ph::RigidBodyWorld world;
    Raven::ph::RigidBodyDescription ball{};
    ball.Shape.Type = Raven::ColliderType::Sphere;
    ball.Shape.Radius = 0.5f;
    ball.Pose.Position = { 0.0f, 10.0f, 0.0f };
    const Raven::ph::RigidBodyId ballId = world.CreateBody(ball);

    Raven::TransformPose pose;
    for (int step = 0; step < 30; ++step)
    {
        pose = Raven::AnimationSystem::Update(machine, 1.0f / 60.0f);
        if (world.Step(1.0f / 60.0f) != Raven::ph::RigidBodyStepResult::Completed)
        {
            return 1;
        }
    }
    Raven::ph::ShapePose ballPose{};
    if (world.TryGetPose(ballId, ballPose) == false)
    {
        return 1;
    }
    std::printf("animated_x=%f ball_y=%f\n", pose.Position.x, ballPose.Position.y);
    return std::abs(pose.Position.x - 2.0f) < 1.0e-3f && ballPose.Position.y < 10.0f ? 0 : 1;
}
