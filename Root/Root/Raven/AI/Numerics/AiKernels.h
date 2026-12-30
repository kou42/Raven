#pragma once

#include "Raven/AI/Numerics/MatrixView.h"

#include <span>
#include <type_traits>

namespace Raven::ai
{
// 小型モデルの学習と推論に使う、逐次CPUの行列計算です。
//
// 共通の契約:
// - 無効なView、形状違い、禁止された重なり、NaNとInfを計算の前に検査し、該当すれば出力先を変更せずに拒否します。
// - 入力が有限でも結果が有限でなければNumericalFailureを返します。このときの出力先の内容は使用できません。
// - 平均化は行いません。batchの平均はLossだけで1回行います。
//
// Viewの引数はテンプレート引数の推論に使わないため、書き込み可能なViewもそのまま入力へ渡せます。
template<std::floating_point T>
using ConstMatrixArgument = std::type_identity_t<ConstMatrixView<T>>;

template<std::floating_point T>
[[nodiscard]] bool IsAllFinite(ConstMatrixView<T> values);

// output = left · right
template<std::floating_point T>
[[nodiscard]] AiStatus MatMul(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, MatrixView<T> output);

// output = left · rightᵀ。順伝播 Y = X·Wᵀ と逆伝播の両方で、転置した行列を作らずに計算します。
template<std::floating_point T>
[[nodiscard]] AiStatus MatMulTransposeRight(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, MatrixView<T> output);

// output = leftᵀ · right。重みの勾配 dW = dYᵀ·X に使います。
template<std::floating_point T>
[[nodiscard]] AiStatus MatMulTransposeLeft(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, MatrixView<T> output);

template<std::floating_point T>
[[nodiscard]] AiStatus Transpose(ConstMatrixArgument<T> input, MatrixView<T> output);

// valuesの各行へ、1行の行列biasを加算します。
template<std::floating_point T>
[[nodiscard]] AiStatus AddBias(ConstMatrixArgument<T> bias, MatrixView<T> values);

// target += scale · source。形状は一致している必要があります。
template<std::floating_point T>
[[nodiscard]] AiStatus AddScaled(std::type_identity_t<T> scale, ConstMatrixArgument<T> source, MatrixView<T> target);

// 列ごとの合計を1行の行列へ書き込みます。バイアスの勾配に使います。
template<std::floating_point T>
[[nodiscard]] AiStatus SumRows(ConstMatrixArgument<T> input, MatrixView<T> output);

// output[i,j] = function(input[i,j])。inputとoutputが同じ領域・同じstrideの場合だけ、重なりを許可します。
template<std::floating_point T, class TFunction>
[[nodiscard]] AiStatus Transform(ConstMatrixArgument<T> input, TFunction function, MatrixView<T> output);

// 要素ごとの積の合計です。失敗した場合はresultを変更しません。
template<std::floating_point T>
[[nodiscard]] AiStatus Dot(ConstMatrixArgument<T> left, ConstMatrixArgument<T> right, T& result);

// (1/行数) Σ (prediction - target)² です。列数では割りません。失敗した場合はresultを変更しません。
template<std::floating_point T>
[[nodiscard]] AiStatus MeanSquaredError(ConstMatrixArgument<T> prediction, ConstMatrixArgument<T> target, T& result);
}
#include "Raven/AI/Numerics/AiKernels.inl"
