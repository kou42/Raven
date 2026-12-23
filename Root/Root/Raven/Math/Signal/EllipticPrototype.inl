#pragma once
#include <numbers>
namespace Raven::math::signal::detail
{
inline double CompleteElliptic(double m)
{
    double a = 1;
    double b = std::sqrt(1 - m);
    for (int i = 0; i < 64; ++i)
    {
        const double next = (a + b) / 2;
        b = std::sqrt(a * b);
        a = next;
        if (std::abs(a - b) <= 1e-15 * a)
        {
            break;
        }
    }
    return std::numbers::pi / (2 * a);
}
struct JacobiValues
{
    double m_Sn;
    double m_Cn;
    double m_Dn;
};
inline JacobiValues Jacobi(double u, double m)
{
    double lo = 0;
    double hi = std::numbers::pi / 2;
    for (int i = 0; i < 64; ++i)
    {
        const double mid = (lo + hi) / 2;
        if (std::ellint_1(std::sqrt(m), mid) < u)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    const double phi = (lo + hi) / 2;
    const double sn = std::sin(phi);
    return {sn, std::cos(phi), std::sqrt(1 - m * sn * sn)};
}
inline SignalResult<AnalogPrototype> EllipticPrototype(std::size_t order, double ripple, double attenuation)
{
    const double eps2 = std::pow(10., ripple / 10) - 1;
    const double m1 = eps2 / (std::pow(10., attenuation / 10) - 1);
    const double target = CompleteElliptic(1 - m1) / (order * CompleteElliptic(m1));
    double lo = 0;
    double hi = 1;
    for (int i = 0; i < 100; ++i)
    {
        const double mid = (lo + hi) / 2;
        const double ratio = CompleteElliptic(1 - mid) / CompleteElliptic(mid);
        if (ratio > target)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    const double m = (lo + hi) / 2;
    if (m <= 0 || m >= 1 || std::abs(CompleteElliptic(1 - m) / CompleteElliptic(m) - target) > 1e-12 * target)
    {
        return {SignalStatus::NumericalFailure};
    }
    const double k = CompleteElliptic(m);
    const double r = std::ellint_1(std::sqrt(1 - m1), std::atan(1 / std::sqrt(eps2)));
    const auto v = Jacobi(k * r / (order * CompleteElliptic(m1)), 1 - m);
    AnalogPrototype result;
    result.m_DCGain = std::pow(10., -ripple / 20);
    result.m_StopEdge = 1 / std::sqrt(m);
    for (std::size_t j = 1; j < order; j += 2)
    {
        const auto s = Jacobi(j * k / order, m);
        const double denominator = 1 - std::pow(s.m_Dn * v.m_Sn, 2);
        const std::complex<double> p =
            -(std::complex<double>(s.m_Cn * s.m_Dn * v.m_Sn * v.m_Cn, s.m_Sn * v.m_Dn)) / denominator;
        const std::complex<double> z(0, 1 / (std::sqrt(m) * s.m_Sn));
        if (std::isfinite(p.real()) == false || std::isfinite(p.imag()) == false || p.real() >= 0)
        {
            return {SignalStatus::NumericalFailure};
        }
        result.m_Poles.push_back(p);
        result.m_Zeros.push_back(z);
    }
    return {SignalStatus::Success, std::move(result)};
}
} // namespace Raven::math::signal::detail
