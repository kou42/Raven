#pragma once

#include "Raven/Physics/Conservation/Diagnostics/ConservationResidual.h"
#include "Raven/Physics/Conservation/Observation/ConservationSnapshot.h"

#include <vector>

namespace Raven::ph::conservation
{
struct BudgetExchange
{
    // 交換の記録元が採取した境界を保持する。評価時にSnapshotから補完すると区間違いを検出できない。
    ConservationObservationStamp m_Before;
    ConservationObservationStamp m_After;
    ConservedQuantity m_Quantity = ConservedQuantity::Mass;
    std::uint64_t m_DefinitionId = 0;
    std::uint64_t m_MembershipGeneration = 0;

    // 同一座標系で積分済みのSI量。既知ゼロもValidを明示し、未取得はMissingのままにする。
    ConservationMeasurement<ObservationValue> m_In;
    ConservationMeasurement<ObservationValue> m_Source;
    ConservationMeasurement<ObservationValue> m_Out;
    ConservationMeasurement<ObservationValue> m_Sink;
};

struct BudgetInterval
{
    const ConservationSnapshot& m_Before;
    const ConservationSnapshot& m_After;
    const BudgetExchange& m_Exchange;
    // 対象量と同じSI単位で、問題の物理尺度を呼び出し側が指定する。
    double m_ReferenceScale = 0.0;
};

enum class BudgetError
{
    None,
    InvalidInterval,
    IncompatibleInterval,
    IncompleteSnapshot,
    IncompleteExchange,
    InvalidExchange,
    InvalidScale,
    ResidualError
};

struct BudgetResult
{
    BudgetError m_Error = BudgetError::None;
    ConservationValidity m_Validity = ConservationValidity::Missing;
    ConservationVerdict m_Verdict = ConservationVerdict::NotEvaluated;
    std::optional<ObservationValue> m_NetExchange;
    std::optional<ObservationValue> m_Residual;
    std::optional<double> m_Norm;
    std::optional<double> m_Threshold;
    std::optional<double> m_Scale;
    double m_GrossExchange = 0.0;
};

struct BudgetSeries
{
    std::vector<BudgetResult> m_Intervals;
    BudgetResult m_Total;
};

BudgetResult EvaluateBudget(const BudgetInterval& interval, ConservationTolerance tolerance);
BudgetSeries EvaluateBudgetSeries(std::span<const BudgetInterval> intervals, ConservationTolerance tolerance);
}
