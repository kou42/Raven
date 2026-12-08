#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"

#include <cmath>

namespace Raven::ph::conservation
{
ConservationThreshold EvaluateConservationThreshold(ConservationTolerance tolerance, double scale)
{
    using Validity = ConservationValidity;
    if (std::isfinite(tolerance.m_Absolute) == false || std::isfinite(tolerance.m_Relative) == false
        || std::isfinite(scale) == false)
    {
        return { Validity::NonFinite, std::nullopt };
    }
    if (tolerance.m_Absolute < 0.0 || tolerance.m_Relative < 0.0 || scale < 0.0)
    {
        return { Validity::InvalidInput, std::nullopt };
    }

    // 積を先に評価し、有限の入力から生じたoverflowを検出する。
    const double relativeLimit = tolerance.m_Relative * scale;
    if (std::isfinite(relativeLimit) == false)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }
    const double threshold = tolerance.m_Absolute + relativeLimit;
    if (std::isfinite(threshold) == false)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }
    return { Validity::Valid, threshold };
}
}
