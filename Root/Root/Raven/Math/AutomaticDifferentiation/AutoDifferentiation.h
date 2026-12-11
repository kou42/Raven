#pragma once
#include "Raven/Math/AutomaticDifferentiation/Dual.h"
#include "Raven/Math/AutomaticDifferentiation/HyperDual.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <tuple>
#include <type_traits>
namespace Raven::math
{
// 前進モード自動微分の入口です。数値微分と異なり刻み幅を持たず、丸め誤差の範囲で解析微分と一致します。
// callable は Dual / HyperDual を受け取れる汎用ラムダ等で書く必要があります（Dual.h の前提を参照）。

// 1変数関数の値と1階微分です。
template<std::floating_point T> struct AutoDerivativeResult
{
    T m_Value = 0;
    T m_Derivative = 0;
};

// 1変数関数の値・1階・2階微分です。
template<std::floating_point T> struct AutoSecondDerivativeResult
{
    T m_Value = 0;
    T m_First = 0;
    T m_Second = 0;
};

// 多変数スカラー関数の値と勾配です。
template<std::floating_point T, std::size_t N> struct AutoGradientResult
{
    T m_Value = 0;
    DenseVector<T, N> m_Gradient{};
};

// f(x) とその微分を Dual<T> 1回の評価で求めます。f は Dual<T> を受け取り Dual<T> を返します。
template<class F, std::floating_point T>
[[nodiscard]] AutoDerivativeResult<T> AutoDifferentiate(F&& f, T x);

// 入れ子の Dual<Dual<T>> で2階微分まで求めます。f は Dual<Dual<T>> を受け取れる必要があります。
template<class F, std::floating_point T>
[[nodiscard]] AutoSecondDerivativeResult<T> AutoSecondDerivative(F&& f, T x);

// 勾配を N 回の前進モード評価で求めます（シード e_i ごとに1回）。
// f は std::array<Dual<T>,N> を受け取り Dual<T> を返します。入力次元が大きい場合は逆モードの ReverseGradient が有利です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] AutoGradientResult<T, N> AutoGradient(F&& f, const DenseVector<T, N>& x);

// ベクトル値関数の出力次元です。F は std::array<Dual<T>,N> を受け取り std::array<Dual<T>,M> を返します。
template<class F, std::floating_point T, std::size_t N>
inline constexpr std::size_t AutoJacobianRowCount = std::tuple_size_v<std::remove_cvref_t<std::invoke_result_t<F&, const std::array<Dual<T>, N>&>>>;

// Jacobian J[i][j] = ∂F_i/∂x_j を N 回の前進モード評価で求めます。行が出力、列が入力です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseMatrixRect<T, AutoJacobianRowCount<F, T, N>, N> AutoJacobian(F&& f, const DenseVector<T, N>& x);

// Hessian を Hyper-Dual 数で求めます。f は std::array<HyperDual<T>,N> を受け取り HyperDual<T> を返します。
// 上三角の N(N+1)/2 回だけ評価して下三角へ写すため、結果は厳密に対称です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseMatrix<T, N> AutoHessian(F&& f, const DenseVector<T, N>& x);

// 方向 v を ε₂、各座標軸を ε₁ に設定します。N 回の評価で H·v を求め、H は格納しません。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> AutoHessianVectorProduct(
    F&& f, const DenseVector<T, N>& x, const DenseVector<T, N>& direction);
}
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.inl"
