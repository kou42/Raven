#include "Raven/Physics/Conservation/Diagnostics/ConservationResidual.h"

#include <cmath>
#include <initializer_list>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;

bool IsFinite(double value)
{
    return std::isfinite(value);
}

bool IsFinite(ConservationVector3 value)
{
    return IsFinite(value.m_X) && IsFinite(value.m_Y) && IsFinite(value.m_Z);
}

double Subtract(double left, double right)
{
    return left - right;
}

ConservationVector3 Subtract(ConservationVector3 left, ConservationVector3 right)
{
    return { left.m_X - right.m_X, left.m_Y - right.m_Y, left.m_Z - right.m_Z };
}

double Norm(double value)
{
    return std::abs(value);
}

double Norm(ConservationVector3 value)
{
    return std::hypot(value.m_X, value.m_Y, value.m_Z);
}

template <typename TValue>
ConservationResidual<TValue> Evaluate(
    ConservationValueKind expectedKind, ConservedQuantity quantity,
    ConservationMeasurement<TValue> before, ConservationMeasurement<TValue> after,
    ConservationMeasurement<TValue> netExchange, const ConservationContext& beforeContext,
    const ConservationContext& afterContext, ConservationTolerance tolerance, double scale)
{
    const auto info = GetConservedQuantityInfo(quantity);
    if (info.has_value() == false || info->m_Kind != expectedKind)
    {
        return { Validity::InvalidInput };
    }

    for (const auto& measurement : { before, after, netExchange })
    {
        if (measurement.m_Validity != Validity::Valid)
        {
            switch (measurement.m_Validity)
            {
            case Validity::Missing:
            case Validity::IncompatibleContext:
            case Validity::NonFinite:
            case Validity::ArithmeticOverflow:
                return { measurement.m_Validity };
            default:
                return { Validity::InvalidInput };
            }
        }
        if (IsFinite(measurement.m_Value) == false)
        {
            return { Validity::NonFinite };
        }
    }

    const Validity contextValidity = ValidateConservationComparison(quantity, beforeContext, afterContext);
    if (contextValidity != Validity::Valid)
    {
        return { contextValidity };
    }
    const ConservationThreshold threshold = EvaluateConservationThreshold(tolerance, scale);
    if (threshold.m_Validity != Validity::Valid)
    {
        return { threshold.m_Validity };
    }

    // after−beforeを先に検査し、交換量による相殺で中間overflowを隠さない。
    const TValue change = Subtract(after.m_Value, before.m_Value);
    if (IsFinite(change) == false)
    {
        return { Validity::ArithmeticOverflow };
    }
    const TValue residual = Subtract(change, netExchange.m_Value);
    const double norm = Norm(residual);
    if (IsFinite(residual) == false || IsFinite(norm) == false)
    {
        return { Validity::ArithmeticOverflow };
    }

    const auto verdict = norm <= *threshold.m_Value ? ConservationVerdict::Pass : ConservationVerdict::Fail;
    return { Validity::Valid, verdict, residual, norm, threshold.m_Value };
}
}

ConservationResidual<double> EvaluateResidual(
    ConservedQuantity quantity, ConservationMeasurement<double> before,
    ConservationMeasurement<double> after, ConservationMeasurement<double> netExchange,
    const ConservationContext& beforeContext, const ConservationContext& afterContext,
    ConservationTolerance tolerance, double scale)
{
    return Evaluate(ConservationValueKind::Scalar, quantity, before, after, netExchange,
        beforeContext, afterContext, tolerance, scale);
}

ConservationResidual<ConservationVector3> EvaluateResidual(
    ConservedQuantity quantity, ConservationMeasurement<ConservationVector3> before,
    ConservationMeasurement<ConservationVector3> after, ConservationMeasurement<ConservationVector3> netExchange,
    const ConservationContext& beforeContext, const ConservationContext& afterContext,
    ConservationTolerance tolerance, double scale)
{
    return Evaluate(ConservationValueKind::Vector, quantity, before, after, netExchange,
        beforeContext, afterContext, tolerance, scale);
}
}
