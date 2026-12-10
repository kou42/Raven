#pragma once
#include "Raven/Math/MathNumeric.h"
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
namespace Raven::math
{
// 近似値と参照値（高精度の計算や解析解）の誤差を測る関数です。精度の検証・ベンチマーク・回帰テストで共通に使います。

// 絶対誤差・相対誤差は既存の AbsoluteError / RelativeError（MathNumeric.h）を使います。

// 2 つの値の間にある表現可能な浮動小数点数の個数（ULP 誤差）です。MathNumeric.h の UlpDistance と同じで、非有限値は nullopt です。
template<UlpFloat T>
[[nodiscard]] std::optional<std::uint64_t> UlpError(T approximation, T reference) noexcept;

// 二乗平均平方根誤差 √(Σ(a_i - r_i)² / n) です。長さが異なる・空の場合は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> RmsError(std::span<const T> approximations, std::span<const T> references) noexcept;

// MeasureError の集計結果です。
template<UlpFloat T>
struct ErrorSummary
{
    T m_MaxAbsoluteError = 0;
    T m_MaxRelativeError = 0;
    std::uint64_t m_MaxUlpError = 0;
    T m_RmsError = 0;
    // 絶対誤差・ULP 誤差が最大になった入力です（複数ある場合は最初のもの）。
    T m_WorstAbsoluteInput = 0;
    T m_WorstUlpInput = 0;
    // 誤差の集計に使った入力の数です（両方が同じ非有限値の入力を含みます）。
    std::size_t m_SampleCount = 0;
    // 近似値と参照値の一方だけが非有限、または異なる非有限値だった入力の数です（誤差の集計からは除きます）。
    std::size_t m_NonFiniteMismatchCount = 0;
};

// inputs の各 x で approximation(x) と reference(x) を比較して誤差を集計します。
// reference は T より高い精度で計算して T へ丸めた値を返すことを想定しています（参照値自体の誤差は ULP 誤差に 0.5 ULP 程度含まれます）。
// 両方が NaN、または同じ符号の無限大の場合は誤差 0 として数えます。相対誤差は参照値が 0 の入力では集計しません（定義できないため）。
template<UlpFloat T, class TApproximation, class TReference>
[[nodiscard]] ErrorSummary<T> MeasureError(TApproximation&& approximation, TReference&& reference, std::span<const T> inputs);

// [lower, upper] を count 点で等分した格子（両端を含む、count >= 2）で MeasureError を行います。count < 2 では lower の 1 点です。
template<UlpFloat T, class TApproximation, class TReference>
[[nodiscard]] ErrorSummary<T> MeasureErrorOnGrid(TApproximation&& approximation, TReference&& reference, T lower, T upper, std::size_t count);

// 2 つの刻み幅での誤差から収束次数 p = log(errorCoarse / errorFine) / log(refinementRatio) を求めます（誤差 ∝ h^p を仮定）。
// refinementRatio は粗い刻み / 細かい刻み（例: h と h/2 なら 2）です。誤差が正でない・比が 1 以下の場合は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> ConvergenceOrder(T errorCoarse, T errorFine, T refinementRatio) noexcept;

// 複数の刻み幅と誤差の組から、log(誤差) を log(刻み幅) に最小二乗で直線当てはめした傾き（収束次数の推定値）を返します。
// 正の値の組が 2 つ未満、長さが異なる、刻み幅がすべて同じ場合は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> EstimateConvergenceOrder(std::span<const T> stepSizes, std::span<const T> errors) noexcept;
}
#include "Raven/Math/Precision/ErrorMetrics.inl"
