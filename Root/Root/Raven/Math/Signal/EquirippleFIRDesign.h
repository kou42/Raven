#pragma once
#include "Raven/Math/Signal/KaiserFIRDesign.h"
namespace Raven::math::signal
{
struct EquirippleBand
{
    double m_Low = 0;
    double m_High = 0;
    double m_Desired = 0;
    double m_Weight = 1;
};
template <std::floating_point T>
[[nodiscard]] SignalResult<OptimalFIRResult<T>> DesignEquirippleFIR(double sampleRate, std::size_t taps,
                                                                    std::span<const EquirippleBand> bands,
                                                                    std::size_t maxIterations = 64);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/EquirippleFIRDesign.inl"
