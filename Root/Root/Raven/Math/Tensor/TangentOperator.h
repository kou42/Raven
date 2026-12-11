#pragma once
#include "Raven/Math/Tensor/TensorNotation.h"
#include <concepts>
#include <cstddef>

// Geometry / Tensor ロードマップ T13（接線作用素・行列非構築型の作用）です。3 次元です。
//
// 接線作用素 A（四階 Tensor）の作用 X ↦ A:X には次の 3 通りの表現があり、すべて同じ結果になります。
// 1. 四階 Tensor: DoubleContract(A, X)（TensorContraction.h）。81 成分を保持します。
// 2. 9×9 行列: ApplyTangentMatrix(K, X) = unflatten(K · flatten(X))、K[3i + j][3k + l] = Aijkl（TensorNotation.h）。
// 3. 行列非構築型: 呼び出し側が「X を受け取り A:X を返す関数」を直接与えます（例: 等方弾性では λ tr(X) I + μ (X + Xᵀ)）。
//    成分を保持しないため、材料モデルが閉じた形の作用を持つ場合にメモリと計算量を削減できます。
// AssembleTangent* は 3. の関数を基底 Ekl（(k, l) 成分だけ 1）に作用させて 1. / 2. を組み立てます（9 回評価）。
//
// 対称性（major symmetry、HasMajorSymmetry）と正定値性は別の性質です。ここでは正定値性を判定しません。
// 共役勾配法などの適用条件は Solver 側で確認してください。
namespace Raven::math::tensor
{
// X ↦ A:X を表す呼び出し可能オブジェクトです。
template<class TAction, class T>
concept TangentAction = Raven::math::detail::VectorElement<T> && requires(TAction& action, const Matrix<T, 3>& value)
{
    { action(value) } -> std::convertible_to<Matrix<T, 3>>;
};

// 作用から 9×9 行列 K[3i + j][3k + l] = (A:Ekl)ij を組み立てます。
template<Raven::math::detail::VectorElement T, TangentAction<T> TAction>
[[nodiscard]] DenseMatrix<T, 9> AssembleTangentMatrix(TAction&& action);

// 作用から四階 Tensor Aijkl = (A:Ekl)ij を組み立てます。
template<Raven::math::detail::VectorElement T, TangentAction<T> TAction>
[[nodiscard]] Tensor4<T> AssembleTangentTensor(TAction&& action);

// 9×9 行列の作用 unflatten(K · flatten(X)) です。
template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr Matrix<T, 3> ApplyTangentMatrix(const DenseMatrix<T, 9>& matrix, const Matrix<T, 3>& value);
}

#include "Raven/Math/Tensor/TangentOperator.inl"
