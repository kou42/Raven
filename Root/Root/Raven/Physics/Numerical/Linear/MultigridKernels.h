#pragma once

#include <cstdint>
#include <span>

namespace Raven::ph::numerical::multigrid
{

// parent は fine の各セルから有効な coarse 添字への対応。各入出力は別領域を使用する。
void RestrictResidual(std::span<const std::uint32_t> parent, std::span<const double> fine, std::span<double> coarse);
void ProlongateCorrection(std::span<const std::uint32_t> parent, std::span<const double> coarse, std::span<double> fine);

inline double SmoothJacobiValue(double value, double residual, double smootherWeight)
{
    return value + smootherWeight * residual;
}

} // namespace Raven::ph::numerical::multigrid
