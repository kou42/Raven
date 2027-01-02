#include "RigidBodyPushEnvironment.h"

#include "Raven/Math/Random/RandomEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace RavenExample
{
namespace Experiment = Raven::experiment;
namespace Physics = Raven::ph;
using Status = Experiment::ExperimentStatus;

namespace
{
constexpr float s_HalfExtent = 0.5f;

Experiment::FeatureSpec WorldFeature(const char* pName, const char* pUnit, std::uint32_t dimension, double limit)
{
    return {pName, pUnit, "world", dimension, Experiment::DType::Float64, -limit, limit};
}

// [-spread, spread)の値。乱数の上位24 bitだけを使い、標準ライブラリの分布の実装差を避ける。
float Jitter(Raven::math::Xoshiro256StarStar& random, float spread)
{
    const float unit = static_cast<float>(random.NextUInt64() >> 40) * 0x1p-24f;
    return (2 * unit - 1) * spread;
}

Physics::RigidBodyDescription BoxDescription(float mass, float x, float z)
{
    Physics::RigidBodyDescription description;
    description.Shape.Type = Raven::ColliderType::Box;
    description.Shape.HalfExtents = {s_HalfExtent, s_HalfExtent, s_HalfExtent};
    description.Pose.Position = {x, s_HalfExtent, z};
    description.Mass = mass;
    return description;
}

void Append(std::vector<double>& values, const Raven::math::Vec3& vector)
{
    values.push_back(vector.x);
    values.push_back(vector.y);
    values.push_back(vector.z);
}

Experiment::EnvironmentStep Failure(Status status)
{
    Experiment::EnvironmentStep step;
    step.m_Result.m_Status = status;
    return step;
}

bool Observe(const Physics::RigidBodyWorld& world, Physics::RigidBodyId id, const RigidBodyPushConfig& config,
    Experiment::Observation& output)
{
    Physics::ShapePose pose;
    Physics::RigidBodyState state;
    if (world.TryGetPose(id, pose) == false || world.TryGetState(id, state) == false)
    {
        return false;
    }
    output.m_Values.reserve(14);
    Append(output.m_Values, pose.Position);
    Append(output.m_Values, pose.Rotation);
    Append(output.m_Values, state.LinearVelocity);
    Append(output.m_Values, state.AngularVelocity);
    output.m_Values.push_back(config.m_TargetX);
    output.m_Values.push_back(config.m_TargetZ);
    return true;
}
}

RigidBodyPushEnvironment::RigidBodyPushEnvironment(RigidBodyPushConfig config) : m_Config(config)
{
    // Worldの値はfloatなので、有限な値は必ずこの範囲に入る。
    constexpr double bound = std::numeric_limits<float>::max();
    m_Schema.m_Features = {WorldFeature("position", "m", 3, bound), WorldFeature("rotation", "rad", 3, bound),
        WorldFeature("linear_velocity", "m/s", 3, bound), WorldFeature("angular_velocity", "rad/s", 3, bound),
        WorldFeature("target_xz", "m", 2, bound)};
    m_Schema.m_Actions = {Experiment::ActionSpec{WorldFeature("force_xz", "N", 2, config.m_MaxForce)}};
}

const Experiment::ExperimentSchema& RigidBodyPushEnvironment::GetSchema() const noexcept
{
    return m_Schema;
}

double RigidBodyPushEnvironment::GetFixedDeltaSeconds() const noexcept
{
    return m_Config.m_FixedDeltaSeconds;
}

std::size_t RigidBodyPushEnvironment::GetWorkingBytes() const noexcept
{
    const std::size_t own = sizeof(RigidBodyPushEnvironment);
    return m_World == nullptr ? own : own + m_World->GetAllocatedBytes();
}

Status RigidBodyPushEnvironment::Reset(std::uint64_t seed, Experiment::Observation& initial)
{
    const float parameters[] = {m_Config.m_Mass, m_Config.m_MaxForce, m_Config.m_FixedDeltaSeconds,
        m_Config.m_ResetPositionSpread, m_Config.m_TargetX, m_Config.m_TargetZ, m_Config.m_PositionTolerance,
        m_Config.m_VelocityTolerance};
    for (const float value : parameters)
    {
        if (std::isfinite(value) == false)
        {
            return Status::NumericalFailure;
        }
    }
    if (m_Config.m_Mass <= 0 || m_Config.m_MaxForce <= 0 || m_Config.m_FixedDeltaSeconds <= 0
        || m_Config.m_ResetPositionSpread < 0 || m_Config.m_PositionTolerance < 0
        || m_Config.m_VelocityTolerance < 0 || m_Config.m_Horizon == 0)
    {
        return Status::InvalidInput;
    }
    if (m_Config.m_ObstacleCount > s_MaxObstacles)
    {
        return Status::LimitReached;
    }

    // 失敗しても以前のWorldを使い続けられるように、別のWorldを完成させてから入れ替える。
    auto world = std::make_unique<Physics::RigidBodyWorld>();
    Physics::RigidBodyDescription floor;
    floor.Shape.Type = Raven::ColliderType::Plane;
    floor.Type = Raven::BodyType::Static;
    if (world->CreateBody(floor).IsValid() == false)
    {
        return Status::InvalidInput;
    }

    Raven::math::Xoshiro256StarStar random(seed);
    const float x = Jitter(random, m_Config.m_ResetPositionSpread);
    const float z = Jitter(random, m_Config.m_ResetPositionSpread);
    auto description = BoxDescription(m_Config.m_Mass, x, z);
    // 力を加えない間も、actionを待つ箱を止めたままにしない。
    description.AllowSleep = false;
    const auto box = world->CreateBody(description);
    if (box.IsValid() == false)
    {
        return Status::InvalidInput;
    }
    for (std::uint32_t index = 0; index < m_Config.m_ObstacleCount; ++index)
    {
        // 各行は0、+1、-1、+2、-2、…の順に並べ、少数でも操作する箱の正面に置く。
        constexpr std::uint32_t columns = 8;
        constexpr float spacing = 1.25f;
        const std::uint32_t column = index % columns;
        const std::uint32_t row = index / columns;
        const float side = row % 2 == 1 ? 1.0f : -1.0f;
        const float obstacleX = 1.5f + spacing * static_cast<float>(column);
        const float obstacleZ = side * spacing * static_cast<float>((row + 1) / 2);
        if (world->CreateBody(BoxDescription(m_Config.m_Mass, obstacleX, obstacleZ)).IsValid() == false)
        {
            return Status::InvalidInput;
        }
    }

    Experiment::Observation observation;
    if (Observe(*world, box, m_Config, observation) == false)
    {
        return Status::NumericalFailure;
    }
    initial = std::move(observation);
    m_World = std::move(world);
    m_Box = box;
    m_Steps = 0;
    m_IsActive = true;
    return Status::Success;
}

Experiment::EnvironmentStep RigidBodyPushEnvironment::Step(const Experiment::Action& requested)
{
    Experiment::EnvironmentStep step;
    auto& result = step.m_Result;
    if (m_IsActive == false || requested.m_Values.size() != 2)
    {
        result.m_Status = Status::InvalidInput;
        return step;
    }
    if (std::isfinite(requested.m_Values[0]) == false || std::isfinite(requested.m_Values[1]) == false)
    {
        result.m_Status = Status::NumericalFailure;
        return step;
    }

    const double limit = m_Config.m_MaxForce;
    const Raven::math::Vec3 force{static_cast<float>(std::clamp(requested.m_Values[0], -limit, limit)), 0.0f,
        static_cast<float>(std::clamp(requested.m_Values[1], -limit, limit))};
    step.m_RequestedAction = requested;
    step.m_AppliedAction.m_Values = {force.x, force.z};

    // Worldは失敗したStepの剛体と時刻を呼ぶ前へ戻すが、先に加えた力は残す。次のStepへ持ち越さないように、
    // 同じ大きさの逆向きの力で0へ戻す。蓄積した力はStepごとに0から始まるため、丸め誤差は残らない。
    const auto removeForce = [this, &force]()
    {
        static_cast<void>(m_World->AddForce(m_Box, {-force.x, 0.0f, -force.z}));
    };
    if (m_World->AddForce(m_Box, force) == false)
    {
        return Failure(Status::NumericalFailure);
    }
    auto outcome = Physics::RigidBodyStepResult::Completed;
    try
    {
        outcome = m_World->Step(m_Config.m_FixedDeltaSeconds);
    }
    catch (...)
    {
        removeForce();
        throw;
    }
    if (outcome != Physics::RigidBodyStepResult::Completed)
    {
        removeForce();
        const bool isNonFinite = outcome == Physics::RigidBodyStepResult::NonFiniteState;
        return Failure(isNonFinite ? Status::NumericalFailure : Status::InvalidInput);
    }

    if (Observe(*m_World, m_Box, m_Config, result.m_Observation) == false)
    {
        // 登録した箱を破棄しないため、通常は起きない。Worldは進んでいるので、Resetまで使わせない。
        m_IsActive = false;
        return Failure(Status::NumericalFailure);
    }
    const auto& values = result.m_Observation.m_Values;
    const double distance = std::hypot(values[0] - m_Config.m_TargetX, values[2] - m_Config.m_TargetZ);
    const double speed = std::hypot(values[6], values[7], values[8]);
    ++m_Steps;
    result.m_Reward = -distance;
    result.m_Terminal = distance <= m_Config.m_PositionTolerance && speed <= m_Config.m_VelocityTolerance;
    result.m_Truncated = result.m_Terminal == false && m_Steps == m_Config.m_Horizon;
    result.m_DecisionTick = m_Steps;
    result.m_PhysicsTick = m_World->GetStepCount();
    m_IsActive = result.m_Terminal == false && result.m_Truncated == false;
    return step;
}
}
