#include "Raven/Physics/Numerical/Interpolation/Interpolation.h"

#include <cmath>

namespace Raven::ph::numerical
{

double InterpolateLinear(double lower, double upper, double fraction)
{
    return std::lerp(lower, upper, fraction);
}

double InterpolateBilinear(const std::array<double, 4>& values, double x, double y)
{
    return InterpolateLinear(InterpolateLinear(values[0], values[1], x),
        InterpolateLinear(values[2], values[3], x), y);
}

double InterpolateTrilinear(const std::array<double, 8>& values, double x, double y, double z)
{
    return InterpolateLinear(InterpolateBilinear({ values[0], values[1], values[2], values[3] }, x, y),
        InterpolateBilinear({ values[4], values[5], values[6], values[7] }, x, y), z);
}

} // namespace Raven::ph::numerical
