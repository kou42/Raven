#include "Raven/AI/Evaluation/PolicyEvaluator.h"

#include <cmath>
#include <numeric>

namespace Raven::ai
{
namespace
{
std::optional<double> Divide(std::size_t numerator, std::size_t denominator)
{
    if (denominator == 0)
    {
        return std::nullopt;
    }
    return static_cast<double>(numerator) / static_cast<double>(denominator);
}
}

std::optional<double> BinaryActionMetrics::GetPrecision() const
{
    return Divide(m_TruePositive, m_TruePositive + m_FalsePositive);
}

std::optional<double> BinaryActionMetrics::GetRecall() const
{
    return Divide(m_TruePositive, m_TruePositive + m_FalseNegative);
}

std::optional<double> BinaryActionMetrics::GetF1() const
{
    return Divide(2 * m_TruePositive, 2 * m_TruePositive + m_FalsePositive + m_FalseNegative);
}

std::optional<double> CategoricalActionMetrics::GetAccuracy() const
{
    return Divide(std::accumulate(m_MatchCounts.begin(), m_MatchCounts.end(), std::size_t(0)),
        std::accumulate(m_ReferenceCounts.begin(), m_ReferenceCounts.end(), std::size_t(0)));
}

std::optional<double> CategoricalActionMetrics::GetPrecision(std::size_t category) const
{
    return Divide(m_MatchCounts[category], m_CandidateCounts[category]);
}

std::optional<double> CategoricalActionMetrics::GetRecall(std::size_t category) const
{
    return Divide(m_MatchCounts[category], m_ReferenceCounts[category]);
}

PolicyComparison CreateComparison(const PolicySchema& schema)
{
    PolicyComparison comparison;
    comparison.m_BinaryActions.resize(schema.GetBinaryDimension());
    for (const std::size_t count : schema.GetCategoryCounts())
    {
        const std::vector<std::size_t> zeros(count, 0);
        comparison.m_CategoricalActions.push_back({ zeros, zeros, zeros });
    }
    return comparison;
}

void AccumulateComparison(const PolicySchema& schema, const experiment::Action& reference, const experiment::Action& candidate,
    PolicyComparison& comparison)
{
    const std::size_t continuousDimension = schema.GetContinuousDimension();
    for (std::size_t index = 0; index < continuousDimension; ++index)
    {
        const double difference = candidate.m_Values[index] - reference.m_Values[index];
        comparison.m_MeanSquaredError += difference * difference;
        comparison.m_MeanAbsoluteError += std::abs(difference);
    }
    for (std::size_t index = 0; index < comparison.m_BinaryActions.size(); ++index)
    {
        BinaryActionMetrics& metrics = comparison.m_BinaryActions[index];
        const bool isExpected = reference.m_Values[continuousDimension + index] == 1.0;
        const bool isPredicted = candidate.m_Values[continuousDimension + index] == 1.0;
        metrics.m_TruePositive += isExpected && isPredicted ? 1 : 0;
        metrics.m_FalsePositive += isExpected == false && isPredicted ? 1 : 0;
        metrics.m_FalseNegative += isExpected && isPredicted == false ? 1 : 0;
        metrics.m_TrueNegative += isExpected == false && isPredicted == false ? 1 : 0;
    }
    const std::size_t categoricalBegin = continuousDimension + comparison.m_BinaryActions.size();
    for (std::size_t index = 0; index < comparison.m_CategoricalActions.size(); ++index)
    {
        CategoricalActionMetrics& metrics = comparison.m_CategoricalActions[index];
        const auto expected = static_cast<std::size_t>(reference.m_Values[categoricalBegin + index]);
        const auto predicted = static_cast<std::size_t>(candidate.m_Values[categoricalBegin + index]);
        ++metrics.m_ReferenceCounts[expected];
        ++metrics.m_CandidateCounts[predicted];
        metrics.m_MatchCounts[expected] += expected == predicted ? 1 : 0;
    }
    ++comparison.m_ComparedCount;
}

void FinalizeComparison(const PolicySchema& schema, PolicyComparison& comparison)
{
    const std::size_t count = comparison.m_ComparedCount * schema.GetContinuousDimension();
    if (count == 0)
    {
        return;
    }
    comparison.m_MeanSquaredError /= static_cast<double>(count);
    comparison.m_MeanAbsoluteError /= static_cast<double>(count);
}
}
