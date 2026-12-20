#include "Raven/Character/CharacterHorizontalVelocityControl.h"
#include "Raven/Math/Control/PIDController.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>

namespace
{
std::size_t g_Allocations = 0;
}

void* operator new(std::size_t size)
{
    ++g_Allocations;
    if (void* pMemory = std::malloc(size == 0 ? 1 : size))
    {
        return pMemory;
    }
    throw std::bad_alloc{};
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

namespace
{
template <typename F>
bool Measure(const char* pName, F&& step)
{
    constexpr int warmup = 10000;
    constexpr int count = 100000;
    double checksum = 0;
    for (int i = 0; i < warmup; ++i)
    {
        checksum += step(i);
    }
    std::array<double, 5> elapsed{};
    const std::size_t initialAllocations = g_Allocations;
    for (double& sample : elapsed)
    {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < count; ++i)
        {
            checksum += step(i);
        }
        sample = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / count;
    }
    std::sort(elapsed.begin(), elapsed.end());
    const std::size_t allocations = g_Allocations - initialAllocations;
    std::cout << pName << ": median ns/step=" << elapsed[2] << ", checksum=" << checksum
        << ", allocations=" << allocations << '\n';
    return allocations == 0;
}
}

int main()
{
    using namespace Raven;
    using namespace Raven::math::control;
    constexpr float h = 1.0f / 60.0f;
    PIDState<float> state{};
    const PIDConfig<float> config{8, 0, 0, -14, 14};
    float velocity = 0;
    const bool pidPassed = Measure("PID P", [&](int i) {
        velocity += h * StepPID(config, state, i % 60 < 30 ? 5.5f : -5.5f, velocity, h).Output;
        return velocity;
    });
    math::Vec2 current{};
    const bool characterPassed = Measure("Character P", [&](int i) {
        const float target = i % 60 < 30 ? 5.5f : -5.5f;
        current = StepHorizontalVelocity(current, {target, -target}, 14.0f, h, HorizontalVelocityMode::Proportional, 8.0f).Velocity;
        return current.x;
    });
    current = {};
    const bool legacyPassed = Measure("Legacy reference", [&](int i) {
        const float target = i % 60 < 30 ? 5.5f : -5.5f;
        current = StepHorizontalVelocity(current, {target, -target}, 14.0f, h, HorizontalVelocityMode::LegacyMoveTowards, 8.0f).Velocity;
        return current.x;
    });
    for (int hz : {30, 60, 120})
    {
        const float dt = 1.0f / static_cast<float>(hz);
        current = {};
        int first10 = 0;
        int first90 = 0;
        int settled = 0;
        int saturated = 0;
        float overshoot = 0;
        for (int i = 1; i <= 3 * hz; ++i)
        {
            if (8.0f * (5.5f - current.x) > 14.0f)
            {
                ++saturated;
            }
            current = StepHorizontalVelocity(current, {5.5f, 0}, 14, dt, HorizontalVelocityMode::Proportional, 8).Velocity;
            if (first10 == 0 && current.x >= .55f)
            {
                first10 = i;
            }
            if (first90 == 0 && current.x >= 4.95f)
            {
                first90 = i;
            }
            if (settled == 0 && current.x >= 5.39f)
            {
                settled = i;
            }
            overshoot = std::max(overshoot, current.x - 5.5f);
        }
        std::cout << hz << " Hz rise=" << (first90 - first10) * dt << " s settle=" << settled * dt
            << " s overshoot=" << overshoot << " final error=" << 5.5f - current.x << " saturated steps=" << saturated << '\n';
    }
    return pidPassed && characterPassed && legacyPassed ? 0 : 1;
}
