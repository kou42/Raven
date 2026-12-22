#pragma once
#include "Raven/Math/Signal/SignalResult.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include <array>
#include <iostream>
#include <numbers>
#include <vector>
namespace SignalTests
{
namespace Math = Raven::math;
namespace Signal = Raven::math::signal;
class Test
{
  public:
    void Check(bool condition, const char* pName)
    {
        if (condition == false)
        {
            if (m_Failures < 20)
            {
                std::cerr << pName << '\n';
            }
            ++m_Failures;
        }
    }
    int Finish(const char* pName) const
    {
        std::cout << pName << " failures=" << m_Failures << '\n';
        return m_Failures == 0 ? 0 : 1;
    }

  private:
    int m_Failures = 0;
};
inline bool Near(double a, double b, double absolute = 1e-11, double relative = 1e-10)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= absolute + relative * std::abs(b);
}
inline bool Equal(std::span<const double> a, std::span<const double> b)
{
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](double x, double y) { return Near(x, y); });
}
inline std::vector<double> Noise(std::size_t count, std::uint64_t stream)
{
    Math::Pcg32 engine(20261223, stream);
    std::vector<double> data(count);
    for (auto& value : data)
    {
        value = Math::SampleNormal<double>(engine);
    }
    return data;
}
inline std::vector<double> Tone(std::size_t size, double rate, double frequency)
{
    std::vector<double> data(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        data[i] = std::sin(2 * std::numbers::pi * frequency * static_cast<double>(i) / rate);
    }
    return data;
}
inline double Amplitude(std::span<const double> values, double rate, double frequency, std::size_t guard)
{
    double ss = 0;
    double cc = 0;
    double sc = 0;
    double sy = 0;
    double cy = 0;
    for (std::size_t i = guard; i < values.size() - guard; ++i)
    {
        const double phase = 2 * std::numbers::pi * frequency * static_cast<double>(i) / rate;
        const double s = std::sin(phase);
        const double c = std::cos(phase);
        ss += s * s;
        cc += c * c;
        sc += s * c;
        sy += s * values[i];
        cy += c * values[i];
    }
    const double determinant = ss * cc - sc * sc;
    return std::hypot((sy * cc - cy * sc) / determinant, (cy * ss - sy * sc) / determinant);
}
} // namespace SignalTests
