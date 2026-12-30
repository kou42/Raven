#pragma once

#include "Raven/AI/Numerics/MatrixView.h"

namespace Raven::ai
{
enum class Activation
{
    Linear,
    // 0での微分は0とします。
    ReLU,
    Tanh
};

[[nodiscard]] bool IsSupportedActivation(Activation activation);

// 活性化関数を各要素へ適用します。inputとoutputは同じ領域でも構いません。
[[nodiscard]] AiStatus ActivationForward(Activation activation, ConstMatrixView<double> input, MatrixView<double> output);

// 損失の、活性化関数の出力に関する勾配を、入力に関する勾配へその場で変換します。
// activatedはActivationForwardの出力です。3種類とも微分を出力だけから計算できるため、入力は保持しません。
[[nodiscard]] AiStatus ActivationBackward(Activation activation, ConstMatrixView<double> activated, MatrixView<double> gradient);
}
