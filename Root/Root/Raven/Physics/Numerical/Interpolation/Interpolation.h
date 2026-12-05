#pragma once

#include <array>

namespace Raven::ph::numerical
{

double InterpolateLinear(double lower, double upper, double fraction);
double InterpolateBilinear(const std::array<double, 4>& values, double x, double y);
double InterpolateTrilinear(const std::array<double, 8>& values, double x, double y, double z);

} // namespace Raven::ph::numerical
