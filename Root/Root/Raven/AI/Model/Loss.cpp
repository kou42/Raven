#include "Raven/AI/Model/Loss.h"

#include "Raven/AI/Numerics/AiKernels.h"
#include "Raven/AI/Numerics/StableMath.h"

#include <cmath>
#include <utility>

namespace Raven::ai
{
AiStatus LossConfig::Validate(std::size_t outputDimension) const
{
    if (m_ContinuousDimension > outputDimension || outputDimension == 0)
    {
        return AiStatus::ShapeMismatch;
    }
    const bool isWeightValid = std::isfinite(m_ContinuousWeight) && std::isfinite(m_BinaryWeight)
        && m_ContinuousWeight >= 0.0 && m_BinaryWeight >= 0.0;
    return isWeightValid ? AiStatus::Success : AiStatus::InvalidInput;
}

AiStatus ComputeLoss(const LossConfig& config, ConstMatrixView<double> prediction, ConstMatrixView<double> target,
    LossResult& result, BatchMatrix<double>& gradient)
{
    if (prediction.IsValid() == false || target.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if ((prediction.GetShape() == target.GetShape()) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    AiStatus status = config.Validate(prediction.GetColumns());
    if (status != AiStatus::Success)
    {
        return status;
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
    for (std::size_t row = 0; row < prediction.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < prediction.GetColumns(); ++column)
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
    }
    newResult.m_Continuous /= batchSize;
    newResult.m_Binary /= batchSize;
    newResult.m_Total = config.m_ContinuousWeight * newResult.m_Continuous + config.m_BinaryWeight * newResult.m_Binary;
    if (std::isfinite(newResult.m_Total) == false || IsAllFinite(std::as_const(newGradient).GetView()) == false)
    {
        return AiStatus::NumericalFailure;
    }
    result = newResult;
    std::swap(gradient, newGradient);
    return AiStatus::Success;
}
}
