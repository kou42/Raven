#pragma once

#include "Raven/AI/Numerics/MatrixView.h"

namespace Raven::ai
{
// 全結合層の計算です。重みを所有しないため、学習中のモデルと推論用のスナップショットで共用します。
// 形状: input[B, Din]、weight[Dout, Din]、bias[1, Dout]、output[B, Dout]

// output = input·weightᵀ + bias
[[nodiscard]] AiStatus DenseForward(ConstMatrixView<double> input, ConstMatrixView<double> weight,
    ConstMatrixView<double> bias, MatrixView<double> output);

// weightGradient = outputGradientᵀ·input、biasGradient = outputGradientの列ごとの合計。
// 平均化は行いません。以前の値へは加算せず、上書きします。
[[nodiscard]] AiStatus DenseParameterGradient(ConstMatrixView<double> input, ConstMatrixView<double> outputGradient,
    MatrixView<double> weightGradient, MatrixView<double> biasGradient);

// inputGradient = outputGradient·weight
[[nodiscard]] AiStatus DenseInputGradient(ConstMatrixView<double> weight, ConstMatrixView<double> outputGradient,
    MatrixView<double> inputGradient);
}
