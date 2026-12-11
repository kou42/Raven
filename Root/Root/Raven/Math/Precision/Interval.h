#pragma once

#include <concepts>
#include <optional>

namespace Raven::math
{
// 有限端点の閉区間です。既定値は [0,0] です。
template<std::floating_point T>
class Interval
{
public:
    Interval() = default;
    [[nodiscard]] static std::optional<Interval> Create(T lower, T upper);
    [[nodiscard]] constexpr T Lower() const noexcept;
    [[nodiscard]] constexpr T Upper() const noexcept;
    [[nodiscard]] constexpr bool Contains(T value) const noexcept;

private:
    Interval(T lower, T upper);
    T m_Lower{};
    T m_Upper{};
};

// IEC 559 の浮動小数点演算を一段ずつ外側へ広げます。fast-math と
// 非正規化数をゼロとして扱うモードでは包含性を保証しません。
// 有限端点で包めないとき、または除数がゼロを含むときは nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Interval<T>> IntervalAdd(const Interval<T>& left, const Interval<T>& right);

template<std::floating_point T>
[[nodiscard]] std::optional<Interval<T>> IntervalSubtract(const Interval<T>& left, const Interval<T>& right);

template<std::floating_point T>
[[nodiscard]] std::optional<Interval<T>> IntervalMultiply(const Interval<T>& left, const Interval<T>& right);

template<std::floating_point T>
[[nodiscard]] std::optional<Interval<T>> IntervalDivide(const Interval<T>& numerator, const Interval<T>& denominator);
}

#include "Raven/Math/Precision/Interval.inl"
