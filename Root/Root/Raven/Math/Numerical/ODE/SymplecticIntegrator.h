#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 二階常微分方程式 x'' = a(x)（加速度が位置だけに依存する系）の積分法です。
// acceleration は const DenseVector<T,N>& を受け取り DenseVector<T,N> を返す callable とします。
// 保存力（a = -∇V/m）の系では、ここにある解法はすべてシンプレクティックで、
// エネルギー誤差が長時間でも有界に振動し、陽的 Euler 法のような単調なドリフトを起こしません。
// 速度に依存する力（減衰・磁場など）は一階系に変換して ExplicitODE / ImplicitODE を使ってください。
// 衝突・拘束・Sub-step など物理固有の更新は Physics 側の責務です。

// 位置と速度を同じ時刻で持つ状態です。
template<std::floating_point T, std::size_t N>
struct SecondOrderState
{
    DenseVector<T, N> m_Position{};
    DenseVector<T, N> m_Velocity{};
};

// 半陰的 Euler 法（Symplectic Euler、1次）です。v ← v + h·a(x)、x ← x + h·v（更新後の速度）の順に更新します。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] SecondOrderState<T, N> SemiImplicitEulerStep(A&& acceleration, const SecondOrderState<T, N>& state, T h);

// 速度 Verlet 法（2次）です。x ← x + h·v + h²/2·a(x)、v ← v + h/2·(a(x) + a(x⁺))。
// 1ステップで a を2回評価します。前ステップの a(x⁺) を再利用すれば1回にできますが、状態を単純に保つため毎回評価します。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] SecondOrderState<T, N> VelocityVerletStep(A&& acceleration, const SecondOrderState<T, N>& state, T h);

// Störmer-Verlet 法（位置 Verlet）の状態です。速度を持たず、現在と1ステップ前の位置を保持します。
template<std::floating_point T, std::size_t N>
struct VerletState
{
    DenseVector<T, N> m_Position{};
    DenseVector<T, N> m_PreviousPosition{};
};

// 初期位置・初期速度から Verlet の状態を作ります。1ステップ前の位置を Taylor 展開 x₀ - h·v₀ + h²/2·a(x₀) で与えます。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] VerletState<T, N> VerletInitialize(A&& acceleration, const SecondOrderState<T, N>& state, T h);

// Störmer-Verlet 法（2次）です。x⁺ = 2x - x⁻ + h²·a(x)。速度を使わないため a の評価は1回です。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] VerletState<T, N> VerletStep(A&& acceleration, const VerletState<T, N>& state, T h);

// Verlet の状態から現在位置の速度を推定します。中心差分には次の位置が必要なため、
// v ≈ (x - x⁻)/h + h/2·a(x) で求めます（2次精度）。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> VerletVelocity(A&& acceleration, const VerletState<T, N>& state, T h);

// Leapfrog 法（2次）の状態です。速度は位置から半ステップずれた時刻 t + h/2 の値です。
template<std::floating_point T, std::size_t N>
struct LeapfrogState
{
    DenseVector<T, N> m_Position{};
    DenseVector<T, N> m_HalfStepVelocity{};
};

// 同時刻の状態から半ステップ速度 v(t + h/2) = v + h/2·a(x) を作ります。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] LeapfrogState<T, N> LeapfrogInitialize(A&& acceleration, const SecondOrderState<T, N>& state, T h);

// Leapfrog 法の1ステップです。x ← x + h·v(t+h/2)、v(t+3h/2) ← v(t+h/2) + h·a(x)。a の評価は1回です。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] LeapfrogState<T, N> LeapfrogStep(A&& acceleration, const LeapfrogState<T, N>& state, T h);

// 半ステップ速度を位置と同じ時刻へ戻した状態 v(t) = v(t+h/2) - h/2·a(x) を返します（エネルギー評価・出力用）。
template<class A, std::floating_point T, std::size_t N>
[[nodiscard]] SecondOrderState<T, N> LeapfrogSynchronize(A&& acceleration, const LeapfrogState<T, N>& state, T h);
}
#include "Raven/Math/Numerical/ODE/SymplecticIntegrator.inl"
