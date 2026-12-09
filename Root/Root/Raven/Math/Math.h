#pragma once

#include <cmath>

#include "Raven/Math/MathConstants.h"
#include "Raven/Math/MathScalar.h"
#include "Raven/Math/MathRounding.h"
#include "Raven/Math/MathNumeric.h"
#include "Raven/Math/MathBit.h"
#include "Raven/Math/MathTrigonometry.h"
#include "Raven/Math/MathExponential.h"
#include "Raven/Math/MathAngle.h"
#include "Raven/Math/MathInterpolation.h"
#include "Raven/Math/MathEasing.h"

namespace Raven
{
namespace math
{

    constexpr float Epsilon = 1e-6f;
    constexpr float Pi = 3.14159265358979323846f;

    constexpr float ToRadians(float deg)
    {
        return deg * Pi / 180.0f;
    }

    constexpr float ToDegrees(float rad)
    {
        return rad * 180.0f / Pi;
    }

    inline bool NearlyEqual(float a, float b, float eps = Epsilon)
    {
        return std::fabs(a - b) <= eps;
    }
}
}