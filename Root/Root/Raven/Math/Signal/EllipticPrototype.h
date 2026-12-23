#pragma once
#include "Raven/Math/Signal/SignalResult.h"
#include <complex>
namespace Raven::math::signal::detail
{
struct AnalogPrototype
{
    std::vector<std::complex<double>> m_Poles;
    std::vector<std::complex<double>> m_Zeros;
    double m_DCGain = 1;
    double m_StopEdge = 0;
};
[[nodiscard]] inline SignalResult<AnalogPrototype> EllipticPrototype(std::size_t order, double ripple,
                                                                     double attenuation);
} // namespace Raven::math::signal::detail
#include "Raven/Math/Signal/EllipticPrototype.inl"
