#include "Raven/AI/Evaluation/PolicyEvaluator.h"

#include <cmath>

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
