#pragma once
#include "Raven/Math/Signal/SignalResult.h"
#include <complex>
#include <numbers>
namespace Raven::math::signal
{
template <std::floating_point T> struct BiquadCoefficients
{
    T m_B0 = 0;
    T m_B1 = 0;
    T m_B2 = 0;
    T m_A1 = 0;
    T m_A2 = 0;
};
template <std::floating_point T> [[nodiscard]] bool IsStableBiquad(const BiquadCoefficients<T>& coefficients);
template <std::floating_point T>
[[nodiscard]] SignalResult<BiquadCoefficients<T>> NormalizeBiquad(double b0, double b1, double b2, double a0, double a1,
                                                                  double a2);
template <std::floating_point T>
[[nodiscard]] SignalResult<std::complex<double>> EvaluateBiquadResponse(const BiquadCoefficients<T>& coefficients,
                                                                        double sampleRate, double frequency);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/Biquad.inl"
