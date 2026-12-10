#pragma once
#include <concepts>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <optional>
#include <array>
#include <algorithm>
namespace Raven::math
{
// 反復求根の結果です。
// m_Residual は最後に評価した |f(m_Value)| です。m_Converged が false の場合も最後の反復値を格納します。
template<std::floating_point T> struct RootResult
{
    T m_Value = std::numeric_limits<T>::quiet_NaN();
    T m_Residual = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    bool m_Converged = false;
};

// 多項式の実根の集合です。m_Roots の先頭 m_Count 個が昇順に並んだ有効な根です。
// 重根は重複度の分だけ同じ値（丸め誤差の範囲で近い値）を格納します。
template<std::floating_point T, std::size_t N> struct PolynomialRoots
{
    std::array<T, N> m_Roots{};
    std::size_t m_Count = 0;
};

// 一次方程式の一意な有限実根を返します。
template<std::floating_point T>
[[nodiscard]] std::optional<T> SolveLinear(T a, T b);

// 二次方程式の実根を返します。重根は2要素に同じ値を格納します。
// 桁落ちを避けるため、q = -(b + sign(b)√D)/2 から x₁ = q/a、x₂ = c/q を求めます。
template<std::floating_point T>
[[nodiscard]] std::optional<std::array<T, 2>> SolveQuadratic(T a, T b, T c);

// 三次方程式 ax³+bx²+cx+d=0 の実根を返します。a=0 または非有限係数は nullopt です。
// 標準形 t³+pt+q に変換し、判別式に応じて三角関数解（実根3個）または Cardano 解（実根1個）を用います。
// 各根は元の多項式で Newton 法を2回適用して丸め誤差を補正します。
template<std::floating_point T>
[[nodiscard]] std::optional<PolynomialRoots<T, 3>> SolveCubic(T a, T b, T c, T d);

// 四次方程式 ax⁴+bx³+cx²+dx+e=0 の実根を返します。a=0 または非有限係数は nullopt です。
// Ferrari 法で2つの二次式に因数分解し、各根を元の多項式の Newton 法で補正します。
// 判別式がほぼ0の重根は相対許容誤差の範囲で実根として扱います。
template<std::floating_point T>
[[nodiscard]] std::optional<PolynomialRoots<T, 4>> SolveQuartic(T a, T b, T c, T d, T e);

// 符号変化区間を二分し、残差または区間幅が許容値以下なら収束とします。
template<class F, std::floating_point T>
[[nodiscard]] RootResult<T> Bisection(F&& f, T a, T b, T tolerance, std::size_t limit = 128);

// 解析導関数を使う Newton 法です。残差で収束を判定します。
template<class F, class D, std::floating_point T>
[[nodiscard]] RootResult<T> NewtonRaphson(F&& f, D&& df, T x, T tolerance, std::size_t limit = 64);

// 割線法で実根を探索します。初期値2点を指定し、残差で収束判定します。
template<class F, std::floating_point T>
[[nodiscard]] RootResult<T> SecantMethod(F&& f, T a, T b, T tolerance, std::size_t limit = 128);

// 符号変化区間を維持する古典的な Regula Falsi 法です。
template<class F, std::floating_point T>
[[nodiscard]] RootResult<T> RegulaFalsi(F&& f, T a, T b, T tolerance, std::size_t limit = 128);

// 一階・二階導関数を用いる Halley 法です。分母が零なら非収束を返します。
template<class F, class D, class DD, std::floating_point T>
[[nodiscard]] RootResult<T> HalleyMethod(F&& f, D&& df, DD&& ddf, T x, T tolerance, std::size_t limit = 64);

// Newton 法の候補が区間中央部を外れる場合は二分法に切り替えます。
template<class F, class D, std::floating_point T>
[[nodiscard]] RootResult<T> SafeguardedNewton(F&& f, D&& df, T a, T b, T tolerance, std::size_t limit = 128);

// Brent 法（逆二次補間・割線法・二分法の組み合わせ）で符号変化区間の根を求めます。
// 補間候補が区間の内側で十分に縮まない場合は二分法に切り替えるため、二分法と同等以上の収束が保証されます。
// 符号変化を保つ区間の半幅が tolerance/2 + 2ε|x| 以下、または残差が0になれば収束とします。
template<class F, std::floating_point T>
[[nodiscard]] RootResult<T> BrentMethod(F&& f, T a, T b, T tolerance, std::size_t limit = 128);
}
#include "Raven/Math/Numerical/RootFinding.inl"
