#include "Raven/Character/CharacterHorizontalVelocityControl.h"
#include "Raven/Math/Control/PIDController.h"

#include <algorithm>
#include <cmath>

namespace Raven
{
namespace
{
float LegacyStep(float current, float target, float maxDelta)
{
    const float delta = target - current;
    if (std::fabs(delta) <= maxDelta)
    {
        return target;
    }
    return current + (delta > 0.0f ? maxDelta : -maxDelta);
}

bool ProportionalStep(float current, float target, float rate, float deltaTime, float gain, float& next)
{
    const math::control::PIDConfig<float> config{gain, 0.0f, 0.0f, -rate, rate};
    math::control::PIDState<float> state{};
    const auto result = math::control::StepPID(config, state, target, current, deltaTime);
    if (result.Status != math::control::PIDStatus::Success)
    {
        return false;
    }
    const float integrated = current + result.Output * deltaTime;
    if (std::isfinite(integrated) == false)
    {
        return false;
    }
    // 大きな刻みでも目標の反対側へ行き過ぎないようにします。
    next = std::clamp(integrated, std::min(current, target), std::max(current, target));
    return true;
}
}

HorizontalVelocityResult StepHorizontalVelocity(math::Vec2 current, math::Vec2 target,
    float rate, float deltaTime, HorizontalVelocityMode mode, float gain) noexcept
{
    if ((mode != HorizontalVelocityMode::Proportional && mode != HorizontalVelocityMode::LegacyMoveTowards) ||
        std::isfinite(gain) == false || gain < 0.0f ||
        std::isfinite(deltaTime) == false || deltaTime < 0.0f || std::isfinite(rate) == false || rate < 0.0f ||
        std::isfinite(current.x) == false || std::isfinite(current.y) == false ||
        std::isfinite(target.x) == false || std::isfinite(target.y) == false)
    {
        return {false, current};
    }
    if (mode == HorizontalVelocityMode::LegacyMoveTowards)
    {
        const float maxDelta = rate * deltaTime;
        return {true, {LegacyStep(current.x, target.x, maxDelta), LegacyStep(current.y, target.y, maxDelta)}};
    }
    if (deltaTime == 0.0f || rate == 0.0f)
    {
        return {true, current};
    }
    math::Vec2 next{};
    if (ProportionalStep(current.x, target.x, rate, deltaTime, gain, next.x) == false ||
        ProportionalStep(current.y, target.y, rate, deltaTime, gain, next.y) == false)
    {
        return {false, current};
    }
    return {true, next};
}
}
