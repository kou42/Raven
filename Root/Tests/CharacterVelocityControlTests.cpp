#include "Raven/Character/CharacterHorizontalVelocityControl.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

int main()
{
    using namespace Raven;
    int failures = 0;
    float previousTerminal = 0;
    for (int hz : {30, 60, 120})
    {
        const float h = 1.0f / static_cast<float>(hz);
        math::Vec2 velocity{};
        for (int i = 0; i < hz * 2; ++i)
        {
            velocity = StepHorizontalVelocity(velocity, {5.5f, 0.0f}, 14.0f, h, HorizontalVelocityMode::Proportional, 8.0f).Velocity;
        }
        if (hz != 30 && std::abs(velocity.x - previousTerminal) > .001f)
        {
            ++failures;
        }
        previousTerminal = velocity.x;
        velocity = {};
        for (float target : {5.5f, 1.8f, 8.0f, 0.0f, -5.5f})
        {
            const float rate = target == 0.0f ? 18.0f : 14.0f;
            for (int i = 0; i < hz * 3; ++i)
            {
                const auto step = StepHorizontalVelocity(velocity, {target, -target}, rate, h, HorizontalVelocityMode::Proportional, 8.0f);
                if (step.IsValid == false || std::abs(step.Velocity.x - velocity.x) / h > rate + 2e-4f ||
                    std::abs(step.Velocity.y - velocity.y) / h > rate + 2e-4f ||
                    step.Velocity.x < std::min(velocity.x, target) || step.Velocity.x > std::max(velocity.x, target))
                {
                    ++failures;
                }
                velocity = step.Velocity;
            }
            if (std::abs(velocity.x - target) > .001f || std::abs(velocity.y + target) > .001f)
            {
                ++failures;
            }
        }
    }
    const math::Vec2 current{1.0f, -1.0f};
    const auto zero = StepHorizontalVelocity(current, {}, 14.0f, 0.0f, HorizontalVelocityMode::Proportional, 8.0f);
    const auto invalid = StepHorizontalVelocity(current, {0.0f, std::numeric_limits<float>::infinity()}, 14.0f, .1f, HorizontalVelocityMode::Proportional, 8.0f);
    if (zero.IsValid == false || zero.Velocity.x != current.x || invalid.IsValid || invalid.Velocity.x != current.x)
    {
        ++failures;
    }
    const auto stopped = StepHorizontalVelocity(current, {}, 0.0f, .1f, HorizontalVelocityMode::Proportional, 8.0f);
    const auto clamped = StepHorizontalVelocity(current, {}, 14.0f, 1.0f, HorizontalVelocityMode::Proportional, 8.0f);
    const auto badGain = StepHorizontalVelocity(current, {}, 14.0f, .1f, HorizontalVelocityMode::Proportional, -1.0f);
    if (stopped.IsValid == false || stopped.Velocity.x != current.x || stopped.Velocity.y != current.y ||
        clamped.IsValid == false || clamped.Velocity.x != 0 || clamped.Velocity.y != 0 || badGain.IsValid)
    {
        ++failures;
    }
    math::Vec2 legacy{};
    math::Vec2 reference{};
    constexpr float h = 1.0f / 60.0f;
    for (float target : {1.8f, 5.5f, 8.0f, 0.0f, -5.5f})
    {
        const float rate = target == 0 ? 18.0f : 14.0f;
        for (int i = 0; i < 180; ++i)
        {
            // 基準 SHA の CharacterController の水平積分式を独立に比較します。
            const float maxDelta = rate * h;
            const float dx = target - reference.x;
            const float dz = -target - reference.y;
            reference.x = std::abs(dx) <= maxDelta ? target : reference.x + (dx > 0.0f ? maxDelta : -maxDelta);
            reference.y = std::abs(dz) <= maxDelta ? -target : reference.y + (dz > 0.0f ? maxDelta : -maxDelta);
            const auto result = StepHorizontalVelocity(legacy, {target, -target}, rate, h, HorizontalVelocityMode::LegacyMoveTowards, 8.0f);
            if (result.IsValid == false || result.Velocity.x != reference.x || result.Velocity.y != reference.y)
            {
                ++failures;
            }
            legacy = result.Velocity;
        }
    }
    std::cout << "Character velocity control failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
