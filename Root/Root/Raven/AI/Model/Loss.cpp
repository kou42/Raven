#include "Raven/AI/Model/Loss.h"

#include "Raven/AI/Numerics/AiKernels.h"
#include "Raven/AI/Numerics/StableMath.h"

#include <cmath>
#include <numeric>
#include <utility>

namespace Raven::ai
{
AiStatus LossConfig::Validate(std::size_t outputDimension) const
{
    if (m_ContinuousDimension > outputDimension || outputDimension == 0)
    {
        return AiStatus::ShapeMismatch;
    }
    std::size_t remaining = outputDimension - m_ContinuousDimension;
    for (const std::size_t count : m_CategoryCounts)
    {
        if (count < 2)
        {
            return AiStatus::InvalidInput;
        }
        if (count > remaining)
        {
            return AiStatus::ShapeMismatch;
        }
        remaining -= count;
    }
    const bool isWeightValid = std::isfinite(m_ContinuousWeight) && std::isfinite(m_BinaryWeight)
        && std::isfinite(m_CategoricalWeight) && m_ContinuousWeight >= 0.0 && m_BinaryWeight >= 0.0
        && m_CategoricalWeight >= 0.0;
    return isWeightValid ? AiStatus::Success : AiStatus::InvalidInput;
}

std::size_t LossConfig::GetTargetDimension(std::size_t outputDimension) const
{
    const std::size_t logitCount = std::accumulate(m_CategoryCounts.begin(), m_CategoryCounts.end(), std::size_t(0));
    return outputDimension - logitCount + m_CategoryCounts.size();
}

AiStatus ComputeLoss(const LossConfig& config, ConstMatrixView<double> prediction, ConstMatrixView<double> target,
    LossResult& result, BatchMatrix<double>& gradient)
{
    if (prediction.IsValid() == false || target.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    AiStatus status = config.Validate(prediction.GetColumns());
    if (status != AiStatus::Success)
    {
        return status;
    }
    if (prediction.GetRows() != target.GetRows()
        || target.GetColumns() != config.GetTargetDimension(prediction.GetColumns()))
    {
        return AiStatus::ShapeMismatch;
    }
    if (IsAllFinite(prediction) == false || IsAllFinite(target) == false)
    {
        return AiStatus::NonFiniteInput;
    }

    BatchMatrix<double> newGradient;
    status = newGradient.Resize(prediction.GetShape());
    if (status != AiStatus::Success)
    {
        return status;
    }
    LossResult newResult;
    const double batchSize = static_cast<double>(prediction.GetRows());
    // 選択より前の列は、予測と正解の列が1対1で対応します。
    const std::size_t scalarDimension = target.GetColumns() - config.m_CategoryCounts.size();
    std::vector<double> logits;
    for (std::size_t row = 0; row < prediction.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < scalarDimension; ++column)
        {
            const double value = prediction(row, column);
            const double expected = target(row, column);
            if (column < config.m_ContinuousDimension)
            {
                const double difference = value - expected;
                newResult.m_Continuous += difference * difference;
                newGradient(row, column) = config.m_ContinuousWeight * 2.0 * difference / batchSize;
                continue;
            }
            if (expected < 0.0 || expected > 1.0)
            {
                return AiStatus::InvalidInput;
            }
            newResult.m_Binary += BinaryCrossEntropyWithLogit(value, expected);
            newGradient(row, column) = config.m_BinaryWeight * (Sigmoid(value) - expected) / batchSize;
        }
        std::size_t begin = scalarDimension;
        for (std::size_t choice = 0; choice < config.m_CategoryCounts.size(); ++choice)
        {
            const std::size_t count = config.m_CategoryCounts[choice];
            const double expected = target(row, scalarDimension + choice);
            // 小数や範囲外の番号は、近い選択肢へ直さずに拒否します。
            if (expected < 0.0 || expected >= static_cast<double>(count) || expected != std::floor(expected))
            {
                return AiStatus::InvalidInput;
            }
            logits.clear();
            for (std::size_t category = 0; category < count; ++category)
            {
                logits.push_back(prediction(row, begin + category));
            }
            double loss = 0.0;
            const std::span<double> choiceGradient = newGradient.GetValues().subspan(row * prediction.GetColumns() + begin, count);
            status = CategoricalCrossEntropyWithLogits(std::span<const double>(logits), static_cast<std::size_t>(expected), loss,
                choiceGradient);
            if (status != AiStatus::Success)
            {
                return status;
            }
            newResult.m_Categorical += loss;
            for (double& value : choiceGradient)
            {
                value *= config.m_CategoricalWeight / batchSize;
            }
            begin += count;
        }
    }
    newResult.m_Continuous /= batchSize;
    newResult.m_Binary /= batchSize;
    newResult.m_Categorical /= batchSize;
    newResult.m_Total = config.m_ContinuousWeight * newResult.m_Continuous + config.m_BinaryWeight * newResult.m_Binary
        + config.m_CategoricalWeight * newResult.m_Categorical;
    if (std::isfinite(newResult.m_Total) == false || IsAllFinite(std::as_const(newGradient).GetView()) == false)
    {
        return AiStatus::NumericalFailure;
    }
    result = newResult;
    std::swap(gradient, newGradient);
    return AiStatus::Success;
}
}
