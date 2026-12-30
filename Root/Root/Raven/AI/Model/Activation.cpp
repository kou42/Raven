#include "Raven/AI/Model/Activation.h"

#include "Raven/AI/Numerics/AiKernels.h"

#include <cmath>

namespace Raven::ai
{
bool IsSupportedActivation(Activation activation)
{
    return activation == Activation::Linear || activation == Activation::ReLU || activation == Activation::Tanh;
}

AiStatus ActivationForward(Activation activation, ConstMatrixView<double> input, MatrixView<double> output)
{
    switch (activation)
    {
    case Activation::Linear:
        return Transform(input, [](double value) { return value; }, output);
    case Activation::ReLU:
        return Transform(input, [](double value) { return value > 0.0 ? value : 0.0; }, output);
    case Activation::Tanh:
        return Transform(input, [](double value) { return std::tanh(value); }, output);
    }
    return AiStatus::InvalidInput;
}

AiStatus ActivationBackward(Activation activation, ConstMatrixView<double> activated, MatrixView<double> gradient)
{
    if (IsSupportedActivation(activation) == false || activated.IsValid() == false || gradient.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if ((activated.GetShape() == gradient.GetShape()) == false)
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(activated, gradient))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite(activated) == false || IsAllFinite(ConstMatrixView<double>(gradient)) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    for (std::size_t row = 0; row < gradient.GetRows(); ++row)
    {
        for (std::size_t column = 0; column < gradient.GetColumns(); ++column)
        {
            const double value = activated(row, column);
            if (activation == Activation::ReLU)
            {
                gradient(row, column) = value > 0.0 ? gradient(row, column) : 0.0;
            }
            else if (activation == Activation::Tanh)
            {
                gradient(row, column) *= 1.0 - value * value;
            }
        }
    }
    return AiStatus::Success;
}
}
