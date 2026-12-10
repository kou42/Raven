#pragma once
#include "Raven/Math/Numerical/IterativeStatus.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 一階常微分方程式 y' = f(t, y)（y ∈ ℝᴺ）の固定刻み陽解法です。
// f は (T t, const DenseVector<T,N>& y) を受け取り DenseVector<T,N>（dy/dt）を返す callable とします。
// 高階の方程式は状態を [位置, 速度, ...] に並べて一階系に変換してください。
// 各 Step 関数は時刻 t の状態 y から t + h の状態を返します。h < 0 で時間を逆向きに進められます。
// 陽解法は硬い（stiff）方程式で |h·λ| が安定領域を超えると発散します。その場合は ImplicitODE を使ってください。

// 陽的 Euler 法（1次、f の評価1回）です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> ExplicitEulerStep(F&& f, T t, const DenseVector<T, N>& y, T h);

// 中点法（2次 Runge-Kutta、f の評価2回）です。y + h·f(t + h/2, y + h/2·f(t, y))。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> MidpointStep(F&& f, T t, const DenseVector<T, N>& y, T h);

// Heun 法（改良 Euler 法、2次台形型 Runge-Kutta、f の評価2回）です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> HeunStep(F&& f, T t, const DenseVector<T, N>& y, T h);

// 古典的4次 Runge-Kutta 法（RK4、f の評価4回）です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> RK4Step(F&& f, T t, const DenseVector<T, N>& y, T h);

// 固定刻み積分で使う陽解法の種類です。
enum class ExplicitODEMethod
{
    Euler,
    Midpoint,
    Heun,
    RK4,
};

// [t0, t1] を stepCount 等分し、指定した陽解法で y(t1) を求めます。
// 刻みは h = (t1 - t0)/stepCount で、最終ステップの時刻は t0 + k·h の累積誤差を避けるため毎回 t0 + k·h から計算します。
// stepCount が0の場合は y0 をそのまま返します。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> IntegrateExplicit(ExplicitODEMethod method, F&& f, T t0, const DenseVector<T, N>& y0, T t1, std::size_t stepCount);
}
#include "Raven/Math/Numerical/ODE/ExplicitODE.inl"
