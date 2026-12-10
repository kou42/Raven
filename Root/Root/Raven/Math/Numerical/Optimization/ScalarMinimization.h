#pragma once
#include "Raven/Math/Numerical/Optimization/OptimizationResult.h"
#include <utility>
namespace Raven::math
{
// 1変数関数の区間 [a, b] 内の局所最小値を求めます。f が区間内で単峰（unimodal）であることを前提とし、
// 単峰でない場合は局所最小値のいずれか（または区間端）を返します。a > b の場合は入れ替えて扱います。

// 黄金分割探索です。毎反復で区間を 1/φ ≈ 0.618 倍に縮め、1反復につき f を1回評価します。
// 区間幅が tolerance 以下で収束です。
template<class F, std::floating_point T>
[[nodiscard]] ScalarMinimumResult<T> GoldenSectionMinimize(F&& f, T a, T b, T tolerance, std::size_t limit = 200);

// Brent 法（放物線補間と黄金分割の組み合わせ）で最小値を求めます（Brent, "Algorithms for Minimization without Derivatives", 1973）。
// 放物線補間が区間内で十分に縮まない場合は黄金分割に切り替えるため、黄金分割探索と同等以上の収束が保証されます。
// 最小点の推定位置 x と区間中点の距離が 2·tol₁ - (b-a)/2 以下（tol₁ = √ε·|x| + tolerance/3）で収束です。
template<class F, std::floating_point T>
[[nodiscard]] ScalarMinimumResult<T> BrentMinimize(F&& f, T a, T b, T tolerance, std::size_t limit = 200);
}
#include "Raven/Math/Numerical/Optimization/ScalarMinimization.inl"
