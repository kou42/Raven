#pragma once

#include "Raven/Math/MathVector.h"

namespace Raven
{
enum class HorizontalVelocityMode
{
    LegacyMoveTowards,
    Proportional
};

struct HorizontalVelocityResult
{
    bool IsValid = false;
    math::Vec2 Velocity{};
};

// Vec2 の x/y は World X/Z の速度 [m/s]。rate は各軸の加速度上限 [m/s²]。
[[nodiscard]] HorizontalVelocityResult StepHorizontalVelocity(
    math::Vec2 current, math::Vec2 target, float rate, float deltaTime,
    HorizontalVelocityMode mode, float gain) noexcept;
}
