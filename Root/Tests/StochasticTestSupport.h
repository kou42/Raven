#pragma once

#include "Raven/Math/Statistics/RunningStatistics.h"
#include <cmath>
#include <iostream>

namespace StochasticTests
{
namespace Math = Raven::math;
inline constexpr std::size_t SampleCount = 65536;

class TestContext
{
public:
    void Check(bool condition, const char* pMessage)
    {
        if (condition == false)
        {
            if (m_Failures < 20)
            {
                std::cerr << pMessage << '\n';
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

inline bool Near(double a, double b, double absolute = 1e-10, double relative = 1e-9)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= absolute + relative * std::max(std::abs(a), std::abs(b));
}

inline void CheckNormal(TestContext& test, const Math::RunningStatistics<double>& samples, double mean, double variance, const char* pName)
{
    const auto actualMean = samples.GetMean();
    const auto actualVariance = samples.GetVariance(Math::VarianceKind::Sample);
    test.Check(actualMean.has_value() && actualVariance.has_value() && samples.GetCount() >= 2, pName);
    if (actualMean.has_value() == false || actualVariance.has_value() == false || samples.GetCount() < 2)
    {
        return;
    }
    const double count = static_cast<double>(samples.GetCount());
    test.Check(Near(*actualMean, mean, 6 * std::sqrt(variance / count) + 1e-10, 0), pName);
    test.Check(Near(*actualVariance, variance, 6 * variance * std::sqrt(2 / (count - 1)) + 1e-10, 0), pName);
    std::cout << pName << " n=" << samples.GetCount() << " mean=" << *actualMean << " variance=" << *actualVariance
        << " ref_mean=" << mean << " ref_var=" << variance << " CI95_half=" << 1.96 * std::sqrt(*actualVariance / count) << '\n';
}

class PairedStatistics
{
public:
    void Add(double x, double y)
    {
        ++m_Count;
        const double dx = x - m_MeanX;
        m_MeanX += dx / static_cast<double>(m_Count);
        m_MeanY += (y - m_MeanY) / static_cast<double>(m_Count);
        m_Cross += dx * (y - m_MeanY);
    }
    double GetCovariance() const
    {
        return m_Cross / static_cast<double>(m_Count - 1);
    }
    void Check(TestContext& test, double covariance, double varianceX, double varianceY, const char* pName) const
    {
        test.Check(m_Count >= 2, pName);
        if (m_Count >= 2)
        {
            const double actual = GetCovariance();
            test.Check(Near(actual, covariance, 6 * std::sqrt((varianceX * varianceY + covariance * covariance) / static_cast<double>(m_Count - 1)) + 1e-10, 0), pName);
            std::cout << pName << " covariance=" << actual << " ref=" << covariance << '\n';
        }
    }

private:
    std::size_t m_Count = 0;
    double m_MeanX = 0;
    double m_MeanY = 0;
    double m_Cross = 0;
};
}
