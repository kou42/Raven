#include "Raven/Character/Tests/CharacterVelocityControlSelfTests.h"
#include "Raven/Animation/CharacterTrajectoryPredictor.h"
#include "Raven/Scene/Scene.h"
#ifdef _DEBUG
#include "Raven/Character/Tests/CharacterCeilingCollisionSelfTests.h"
#endif

#include <cmath>
#include <limits>

namespace Raven::tests
{
#ifdef _DEBUG
void RunCharacterPhysicsGroundQuerySelfTests();
void RunCharacterCrushReactionSelfTests();
#endif

bool RunCharacterVelocityControlSelfTests()
{
    constexpr float step = 1.0f / 60.0f;
    for (const auto mode : {HorizontalVelocityMode::LegacyMoveTowards, HorizontalVelocityMode::Proportional})
    {
        CharacterControllerConfig config{};
        config.VelocityMode = mode;
        CharacterController controller(config);
        TransformComponent transform{};
        CharacterControllerInput input{};
        input.Move = {0.0f, 1.0f};
        input.Run = true;
        MotionTrajectoryFeatureConfig trajectoryConfig{};
        trajectoryConfig.FutureTimeOffsets = {step, 2 * step, 10 * step, 30 * step};
        std::vector<MotionTrajectoryPoint> trajectory;
        if (CharacterTrajectoryPredictor::Predict(controller, input, transform, trajectoryConfig, {}, trajectory) == false ||
            trajectory.size() != trajectoryConfig.FutureTimeOffsets.size() || controller.GetVelocity().LengthSq() != 0.0f)
        {
            return false;
        }
        std::size_t pointIndex = 0;
        for (int i = 1; i <= 30; ++i)
        {
            if (controller.Update(input, step, transform) == false)
            {
                return false;
            }
            if (i == 1 || i == 2 || i == 10 || i == 30)
            {
                if (std::abs(trajectory[pointIndex].Position.z - transform.Position.z) > 1e-4f ||
                    std::abs(trajectory[pointIndex].Position.x - transform.Position.x) > 1e-4f ||
                    std::abs(trajectory[pointIndex].Direction.z - 1.0f) > 2e-5f)
                {
                    return false;
                }
                ++pointIndex;
            }
        }
        input.HasHorizontalVelocityOverride = true;
        input.HorizontalVelocityOverride = {3.0f, -2.0f};
        if (controller.Update(input, step, transform) == false ||
            controller.GetVelocity().x != 3.0f || controller.GetVelocity().z != -2.0f)
        {
            return false;
        }
        input.HasHorizontalVelocityOverride = false;
        input.Dash = true;
        if (controller.Update(input, step, transform) == false || controller.IsDashing() == false ||
            std::abs(controller.GetVelocity().z - controller.GetDashAction().GetConfig().Speed) > 1e-5f)
        {
            return false;
        }
        if (controller.RestoreAfterRagdoll({0, 0, 0}, 0, {2, -5, -1.5f}, true, transform) == false)
        {
            return false;
        }
        input = {};
        if (controller.Update(input, step, transform) == false || std::isfinite(controller.GetVelocity().x) == false)
        {
            return false;
        }
        if (mode == HorizontalVelocityMode::Proportional)
        {
            const math::Vec3 previous = controller.GetVelocity();
            input.Move.x = std::numeric_limits<float>::infinity();
            if (controller.Update(input, step, transform) || controller.GetVelocity().x != previous.x || controller.GetVelocity().z != previous.z)
            {
                return false;
            }
        }
    }

    CharacterControllerConfig config{};
    config.VelocityMode = HorizontalVelocityMode::Proportional;
    {
        Scene scene;
        Entity ground = scene.CreateEntity("ControlGround");
        auto& groundCollider = ground.AddComponent<ColliderComponent>();
        groundCollider.Type = ColliderType::Plane;
        groundCollider.PlaneNormal = {0, 1, 0};
        Entity wall = scene.CreateEntity("ControlWall");
        wall.GetComponent<TransformComponent>().Position = {1.25f, 1.0f, 0.0f};
        auto& wallCollider = wall.AddComponent<ColliderComponent>();
        wallCollider.Type = ColliderType::Box;
        wallCollider.HalfExtents = {.25f, 1.0f, 5.0f};
        CharacterController controller(config);
        TransformComponent transform{};
        CharacterControllerInput input{};
        input.Move.x = 1;
        for (int i = 0; i < 120; ++i)
        {
            if (controller.Update(input, step, scene, transform) == false)
            {
                return false;
            }
        }
        if (transform.Position.x < .60f || transform.Position.x > .66f || std::abs(controller.GetVelocity().x) > 1e-3f)
        {
            return false;
        }
    }
    {
        Scene scene;
        Entity platform = scene.CreateEntity("ControlPlatform");
        platform.GetComponent<TransformComponent>().Position = {0, -.1f, 0};
        auto& collider = platform.AddComponent<ColliderComponent>();
        collider.Type = ColliderType::Box;
        collider.HalfExtents = {2, .1f, 2};
        auto& body = platform.AddComponent<RigidBodyComponent>();
        body.SetBodyType(BodyType::Kinematic);
        body.UseGravity = false;
        CharacterController controller(config);
        TransformComponent transform{};
        CharacterControllerInput input{};
        if (controller.UpdateWithMovingPlatforms(input, step, scene, transform) == false || controller.IsOnMovingPlatform() == false)
        {
            return false;
        }
        platform.GetComponent<TransformComponent>().Position.x += .5f;
        if (controller.UpdateWithMovingPlatforms(input, .5f, scene, transform) == false ||
            std::abs(transform.Position.x - .5f) > 2e-3f || std::abs(controller.GetMovingPlatformVelocity().x - 1.0f) > 2e-3f)
        {
            return false;
        }
    }
#ifdef _DEBUG
    // 既存の assert ベースの回帰は Debug 構成で実際に実行します。
    RunCharacterCeilingCollisionSelfTests();
    RunCharacterPhysicsGroundQuerySelfTests();
    RunCharacterCrushReactionSelfTests();
#endif
    return true;
}
}
