#pragma once
#include "Raven/Math/Numerical/Optimization/OptimizationResult.h"
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
namespace Raven::math
{
// Nelder-Mead 単体法（滑降シンプレックス法）で min f(x) を求めます。勾配を使わないため、微分不能・ノイズを含む関数にも使えます。
// 初期単体は x と、各成分を initialStep だけずらした N 点です（initialStep の成分が0・非有限の場合は InvalidArgument です）。
// 係数は標準値（反射1、拡大2、収縮1/2、縮小1/2）です。
// 単体の頂点の関数値の幅 max f - min f と、最良点からの最大距離（∞ノルム）の両方が tolerance 以下で収束です。
// 収束の理論保証はなく（N >= 2 で非停留点に収束する反例が知られています）、高次元では遅くなります。
// m_GradientNorm は使わないため NaN です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] OptimizationResult<T, N> NelderMead(F&& f, const DenseVector<T, N>& x, const DenseVector<T, N>& initialStep, T tolerance, std::size_t limit = 10000);
}
#include "Raven/Math/Numerical/Optimization/NelderMead.inl"
