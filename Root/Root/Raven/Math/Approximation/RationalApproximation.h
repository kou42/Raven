#pragma once
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>
namespace Raven::math
{
// 有理関数 R(x) = P(x - center) / Q(x - center) です。係数はいずれも (x - center) の昇冪順です。
// 多項式では近似しにくい極や漸近的な振る舞いを少ない係数で表せます。Q が 0 になる点では IEEE 754 の除算結果（±∞ / NaN）になります。
template<std::floating_point T>
struct RationalFunction
{
    std::vector<T> m_Numerator;
    std::vector<T> m_Denominator;
    T m_Center = 0;
};

template<std::floating_point T>
[[nodiscard]] T EvaluateRational(const RationalFunction<T>& function, T x) noexcept;

// Taylor 係数 c_0, c_1, ...（MakeTaylorCoefficients の出力、(x - center) の昇冪順）から [m/n] Padé 近似を作ります。
// P/Q の Taylor 展開が c_0..c_{m+n} と一致するよう Q の係数を連立一次方程式で求め、Q の定数項は 1 に正規化します。
// 係数が m + n + 1 個未満、または方程式が特異（Padé 表の退化）の場合は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<RationalFunction<T>> PadeApproximant(std::span<const T> taylorCoefficients, std::size_t numeratorDegree, std::size_t denominatorDegree, T center = 0);
}
#include "Raven/Math/Approximation/RationalApproximation.inl"
