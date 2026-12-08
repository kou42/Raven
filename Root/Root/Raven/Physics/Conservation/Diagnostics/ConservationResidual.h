#pragma once

#include "Raven/Physics/Conservation/Core/ConservationContext.h"
#include "Raven/Physics/Conservation/Diagnostics/ConservationTolerance.h"

#include <optional>

namespace Raven::ph::conservation
{
enum class ConservationVerdict
{
    NotEvaluated,
    Pass,
    Fail
};

template <typename TValue>
struct ConservationMeasurement
{
    TValue m_Value{};
    ConservationValidity m_Validity = ConservationValidity::Missing;
};

template <typename TValue>
struct ConservationResidual
{
    ConservationValidity m_Validity = ConservationValidity::Missing;
    ConservationVerdict m_Verdict = ConservationVerdict::NotEvaluated;
    std::optional<TValue> m_Residual;
    std::optional<double> m_Norm;
    std::optional<double> m_Threshold;
};

// netExchangeは区間全体の流入＋source−流出−sink。既知のゼロも明示的にValidを渡す。
// 全測定値は同じSI単位で、座標変換や補間は呼び出し側が行う。
ConservationResidual<double> EvaluateResidual(
    ConservedQuantity quantity, ConservationMeasurement<double> before,
    ConservationMeasurement<double> after, ConservationMeasurement<double> netExchange,
    const ConservationContext& beforeContext, const ConservationContext& afterContext,
    ConservationTolerance tolerance, double scale);

ConservationResidual<ConservationVector3> EvaluateResidual(
    ConservedQuantity quantity, ConservationMeasurement<ConservationVector3> before,
    ConservationMeasurement<ConservationVector3> after, ConservationMeasurement<ConservationVector3> netExchange,
    const ConservationContext& beforeContext, const ConservationContext& afterContext,
    ConservationTolerance tolerance, double scale);
}
