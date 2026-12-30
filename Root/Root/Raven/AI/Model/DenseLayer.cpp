#include "Raven/AI/Model/DenseLayer.h"

#include "Raven/AI/Numerics/AiKernels.h"

namespace Raven::ai
{
AiStatus DenseForward(ConstMatrixView<double> input, ConstMatrixView<double> weight, ConstMatrixView<double> bias,
    MatrixView<double> output)
{
    // AddBiasで失敗してもoutputを変更しないよう、biasを先に検査します。
    if (bias.IsValid() == false || output.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (bias.GetRows() != 1 || bias.GetColumns() != output.GetColumns())
    {
        return AiStatus::ShapeMismatch;
    }
    if (Overlaps(bias, output))
    {
        return AiStatus::AliasedOutput;
    }
    if (IsAllFinite(bias) == false)
    {
        return AiStatus::NonFiniteInput;
    }
    const AiStatus status = MatMulTransposeRight(input, weight, output);
    return status == AiStatus::Success ? AddBias(bias, output) : status;
}

AiStatus DenseParameterGradient(ConstMatrixView<double> input, ConstMatrixView<double> outputGradient,
    MatrixView<double> weightGradient, MatrixView<double> biasGradient)
{
    if (weightGradient.IsValid() == false || biasGradient.IsValid() == false)
    {
        return AiStatus::InvalidInput;
    }
    if (biasGradient.GetRows() != 1 || biasGradient.GetColumns() != outputGradient.GetColumns())
    {
        return AiStatus::ShapeMismatch;
    }
    if (outputGradient.IsValid() && (Overlaps(outputGradient, biasGradient) || Overlaps(weightGradient, biasGradient)))
    {
        return AiStatus::AliasedOutput;
    }
    const AiStatus status = MatMulTransposeLeft(outputGradient, input, weightGradient);
    return status == AiStatus::Success ? SumRows(outputGradient, biasGradient) : status;
}

AiStatus DenseInputGradient(ConstMatrixView<double> weight, ConstMatrixView<double> outputGradient,
    MatrixView<double> inputGradient)
{
    return MatMul(outputGradient, weight, inputGradient);
}
}
