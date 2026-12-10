#include "Raven/Math/MathQuatanion.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>

namespace
{
using namespace Raven::math;

template<class TWork>
void Measure(const char* pLabel, TWork work)
{
    using Clock = std::chrono::steady_clock;
    constexpr int BatchCount = 2048;
    std::array<double, 7> samples{};
    float checksum = work(1);
    for (double& sample : samples)
    {
        const auto start = Clock::now();
        checksum += work(BatchCount);
        sample = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    std::ranges::sort(samples);
    std::printf("%s %.3f ms checksum %.9g\n", pLabel, samples[samples.size() / 2], checksum);
}
}

int main()
{
    using namespace Raven::math;
    std::array<Vec3, 256> inputs{};
    std::uint32_t state = 833u;
    for (Vec3& input : inputs)
    {
        state = state * 1664525u + 1013904223u;
        const float x = static_cast<float>(state >> 16) / 65536.0f;
        input = {x, x * 0.5f + 0.125f, 1.0f - x};
    }
    const auto measureInput = [&](const char* pLabel, auto operation)
    {
        Measure(pLabel, [&](int count)
        {
            float sum = 0.0f;
            for (int batch = 0; batch < count; ++batch)
            {
                const float offset = static_cast<float>(batch) / 4096.0f;
                for (const Vec3& input : inputs)
                {
                    sum += operation(input, offset);
                }
            }
            return sum;
        });
    };
    measureInput("Vec3", [](const Vec3& input, float offset)
    {
        return Vec3::Dot(input.Normalized(), Vec3{offset, 0.25f, 0.5f});
    });
    const Mat4 matrix = Mat4::RotationY(0.37f);
    measureInput("Mat4", [&](const Vec3& input, float offset)
    {
        const Mat4 translated = matrix * Mat4::Translation(input);
        return (translated * Vec4{input, offset}).z;
    });
    const Quat rotation = Quat::FromEulerXYZ(0.1f, 0.2f, 0.3f);
    measureInput("Quat", [&](const Vec3& input, float offset)
    {
        return rotation.Rotate(input + Vec3{offset, 0, 0}).z;
    });
}
