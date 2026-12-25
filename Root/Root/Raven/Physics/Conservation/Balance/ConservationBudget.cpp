#include "Raven/Physics/Conservation/Balance/ConservationBudget.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;
using Verdict = ConservationVerdict;

BudgetResult Reject(BudgetError error, Validity validity)
{
    BudgetResult result;
    result.m_Error = error;
    result.m_Validity = validity;
    return result;
}

bool IsFinite(double value)
{
    return std::isfinite(value);
}

bool IsFinite(ConservationVector3 value)
{
    return IsFinite(value.m_X) && IsFinite(value.m_Y) && IsFinite(value.m_Z);
}

double Magnitude(double value)
{
    return std::abs(value);
}

double Magnitude(ConservationVector3 value)
{
    return std::hypot(value.m_X, value.m_Y, value.m_Z);
}

double Combine(double current, double value, double sign)
{
    return current + sign * value;
}

ConservationVector3 Combine(ConservationVector3 current, ConservationVector3 value, double sign)
{
    return {current.m_X + sign * value.m_X, current.m_Y + sign * value.m_Y,
        current.m_Z + sign * value.m_Z};
}

BudgetResult ValidateInterval(const BudgetInterval& interval)
{
    const auto& exchange = interval.m_Exchange;
    const auto& before = interval.m_Before.GetStamp();
    const auto& after = interval.m_After.GetStamp();
    if (GetConservedQuantityInfo(exchange.m_Quantity).has_value() == false)
    {
        return Reject(BudgetError::InvalidInterval, Validity::InvalidInput);
    }
    for (const auto* pStamp : {&before, &after, &exchange.m_Before, &exchange.m_After})
    {
        const auto validity = pStamp->Validate();
        if (validity != Validity::Valid)
        {
            return Reject(BudgetError::InvalidInterval, validity);
        }
    }
    const auto context = ValidateConservationComparison(exchange.m_Quantity, before.m_Context, after.m_Context);
    if (context != Validity::Valid || before.m_Phase != ObservationPhase::Before
        || after.m_Phase != ObservationPhase::After || before.m_RunId != after.m_RunId
        || before.m_Epoch != after.m_Epoch || before.m_StateGeneration > after.m_StateGeneration
        || before.Matches(exchange.m_Before) == false || after.Matches(exchange.m_After) == false
        || interval.m_Before.GetMembershipGeneration() != exchange.m_MembershipGeneration
        || interval.m_After.GetMembershipGeneration() != exchange.m_MembershipGeneration)
    {
        return Reject(BudgetError::IncompatibleInterval, Validity::IncompatibleContext);
    }
    const auto& first = *interval.m_Before.Find(exchange.m_Quantity);
    const auto& last = *interval.m_After.Find(exchange.m_Quantity);
    for (const auto* pValue : {&first, &last})
    {
        if (pValue->m_Coverage != Coverage::Complete || pValue->m_Validity != Validity::Valid)
        {
            const auto validity = pValue->m_Validity == Validity::Valid ? Validity::Missing : pValue->m_Validity;
            return Reject(BudgetError::IncompleteSnapshot, validity);
        }
    }
    // Snapshotは所有者一覧を持たないため、集合変更は選択ID・世代・期待件数で検出する。
    if (first.m_DefinitionId != exchange.m_DefinitionId || last.m_DefinitionId != exchange.m_DefinitionId
        || first.m_Expected != last.m_Expected)
    {
        return Reject(BudgetError::IncompatibleInterval, Validity::IncompatibleContext);
    }
    if (IsFinite(interval.m_ReferenceScale) == false || interval.m_ReferenceScale < 0.0)
    {
        return Reject(BudgetError::InvalidScale, IsFinite(interval.m_ReferenceScale)
            ? Validity::InvalidInput : Validity::NonFinite);
    }
    return {};
}

template <typename TValue>
BudgetResult Evaluate(ConservedQuantity quantity, const ConservationSnapshot& before,
    const ConservationSnapshot& after, TValue net, double gross, double reference, ConservationTolerance tolerance)
{
    const auto& first = std::get<TValue>(before.Find(quantity)->m_Value);
    const auto& last = std::get<TValue>(after.Find(quantity)->m_Value);
    // 交換の絶対規模は相殺前に評価し、大きな流入と流出が同時にあっても尺度を失わない。
    const double scale = std::max({Magnitude(first), Magnitude(last), gross, reference});
    if (IsFinite(scale) == false)
    {
        return Reject(BudgetError::InvalidScale, Validity::ArithmeticOverflow);
    }
    const auto residual = EvaluateResidual(quantity, ConservationMeasurement<TValue>{first, Validity::Valid},
        {last, Validity::Valid}, {net, Validity::Valid}, before.GetStamp().m_Context,
        after.GetStamp().m_Context, tolerance, scale);

    BudgetResult result;
    result.m_NetExchange = net;
    result.m_GrossExchange = gross;
    result.m_Scale = scale;
    result.m_Validity = residual.m_Validity;
    result.m_Verdict = residual.m_Verdict;
    result.m_Norm = residual.m_Norm;
    result.m_Threshold = residual.m_Threshold;
    if (residual.m_Residual.has_value())
    {
        result.m_Residual = *residual.m_Residual;
    }
    else
    {
        result.m_Error = BudgetError::ResidualError;
    }
    return result;
}

template <typename TValue>
BudgetResult EvaluateExchange(const BudgetInterval& interval, ConservationTolerance tolerance)
{
    const auto& exchange = interval.m_Exchange;
    TValue net{};
    double gross = 0.0;
    for (const auto* pTerm : {&exchange.m_In, &exchange.m_Source, &exchange.m_Out, &exchange.m_Sink})
    {
        if (pTerm->m_Validity != Validity::Valid)
        {
            const auto error = pTerm->m_Validity == Validity::Missing
                ? BudgetError::IncompleteExchange : BudgetError::InvalidExchange;
            return Reject(error, pTerm->m_Validity);
        }
        const auto* pValue = std::get_if<TValue>(&pTerm->m_Value);
        if (pValue == nullptr)
        {
            return Reject(BudgetError::InvalidExchange, Validity::InvalidInput);
        }
        if (IsFinite(*pValue) == false)
        {
            return Reject(BudgetError::InvalidExchange, Validity::NonFinite);
        }
        const double sign = pTerm == &exchange.m_In || pTerm == &exchange.m_Source ? 1.0 : -1.0;
        net = Combine(net, *pValue, sign);
        gross += Magnitude(*pValue);
        if (IsFinite(net) == false || IsFinite(gross) == false)
        {
            return Reject(BudgetError::InvalidExchange, Validity::ArithmeticOverflow);
        }
    }
    return Evaluate(exchange.m_Quantity, interval.m_Before, interval.m_After,
        net, gross, interval.m_ReferenceScale, tolerance);
}

bool IsContinuous(const BudgetInterval& previous, const BudgetInterval& next)
{
    const auto& end = previous.m_After;
    const auto& start = next.m_Before;
    const auto quantity = previous.m_Exchange.m_Quantity;
    // 同じ境界を前区間のAfterと次区間のBeforeで観測するため、段階だけを揃えて比較する。
    auto boundary = end.GetStamp();
    boundary.m_Phase = ObservationPhase::Before;
    return quantity == next.m_Exchange.m_Quantity
        && boundary.Matches(start.GetStamp())
        && end.GetMembershipGeneration() == start.GetMembershipGeneration()
        && end.Find(quantity)->m_DefinitionId == start.Find(quantity)->m_DefinitionId
        && end.Find(quantity)->m_Expected == start.Find(quantity)->m_Expected
        && end.Find(quantity)->m_Value == start.Find(quantity)->m_Value;
}

template <typename TValue>
BudgetResult EvaluateTotal(std::span<const BudgetInterval> intervals,
    const std::vector<BudgetResult>& results, ConservationTolerance tolerance)
{
    TValue net{};
    double gross = 0.0;
    double reference = 0.0;
    for (std::size_t i = 0; i < intervals.size(); ++i)
    {
        net = Combine(net, std::get<TValue>(*results[i].m_NetExchange), 1.0);
        gross += results[i].m_GrossExchange;
        reference = std::max(reference, intervals[i].m_ReferenceScale);
        if (IsFinite(net) == false || IsFinite(gross) == false)
        {
            return Reject(BudgetError::InvalidExchange, Validity::ArithmeticOverflow);
        }
    }
    // 区間残差の合計ではなく、初終の独立した観測値と累積した実交換を比較する。
    return Evaluate(intervals.front().m_Exchange.m_Quantity, intervals.front().m_Before,
        intervals.back().m_After, net, gross, reference, tolerance);
}
}

BudgetResult EvaluateBudget(const BudgetInterval& interval, ConservationTolerance tolerance)
{
    const auto validation = ValidateInterval(interval);
    if (validation.m_Error != BudgetError::None)
    {
        return validation;
    }
    const auto info = GetConservedQuantityInfo(interval.m_Exchange.m_Quantity);
    if (info->m_Kind == ConservationValueKind::Scalar)
    {
        return EvaluateExchange<double>(interval, tolerance);
    }
    return EvaluateExchange<ConservationVector3>(interval, tolerance);
}

BudgetSeries EvaluateBudgetSeries(std::span<const BudgetInterval> intervals, ConservationTolerance tolerance)
{
    BudgetSeries series;
    if (intervals.empty())
    {
        series.m_Total = Reject(BudgetError::InvalidInterval, Validity::Missing);
        return series;
    }
    series.m_Intervals.reserve(intervals.size());
    for (const auto& interval : intervals)
    {
        series.m_Intervals.push_back(EvaluateBudget(interval, tolerance));
    }
    for (std::size_t i = 0; i < intervals.size(); ++i)
    {
        const auto& result = series.m_Intervals[i];
        if (result.m_Verdict == Verdict::NotEvaluated)
        {
            series.m_Total = Reject(result.m_Error, result.m_Validity);
            return series;
        }
        if (i != 0 && IsContinuous(intervals[i - 1], intervals[i]) == false)
        {
            series.m_Total = Reject(BudgetError::IncompatibleInterval, Validity::IncompatibleContext);
            return series;
        }
    }
    const auto info = GetConservedQuantityInfo(intervals.front().m_Exchange.m_Quantity);
    if (info->m_Kind == ConservationValueKind::Scalar)
    {
        series.m_Total = EvaluateTotal<double>(intervals, series.m_Intervals, tolerance);
    }
    else
    {
        series.m_Total = EvaluateTotal<ConservationVector3>(intervals, series.m_Intervals, tolerance);
    }
    return series;
}
}
