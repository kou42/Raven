#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
Interval<T>::Interval(T lower, T upper)
    : m_Lower(lower), m_Upper(upper)
{
}

template<std::floating_point T>
std::optional<Interval<T>> Interval<T>::Create(T lower, T upper)
{
    static_assert(std::numeric_limits<T>::is_iec559);
    if (std::isfinite(lower) == false || std::isfinite(upper) == false || lower > upper)
    {
        return std::nullopt;
    }
    return Interval(lower, upper);
}

template<std::floating_point T>
constexpr T Interval<T>::Lower() const noexcept
{
    return m_Lower;
}

template<std::floating_point T>
constexpr T Interval<T>::Upper() const noexcept
{
    return m_Upper;
}

template<std::floating_point T>
constexpr bool Interval<T>::Contains(T value) const noexcept
{
    return m_Lower <= value && value <= m_Upper;
}

namespace detail
{
template<std::floating_point T>
std::optional<Interval<T>> OutwardInterval(T lower, T upper)
{
    // 演算値の両側に隣接する表現可能値を取ります。丸めモードは変更しません。
    constexpr T infinity = std::numeric_limits<T>::infinity();
    return Interval<T>::Create(std::nextafter(lower, -infinity), std::nextafter(upper, infinity));
}

template<std::floating_point T, class TOperation>
std::optional<Interval<T>> IntervalCornerExtrema(
    const Interval<T>& left, const Interval<T>& right, TOperation operation)
{
    const std::array values{operation(left.Lower(), right.Lower()), operation(left.Lower(), right.Upper()),
        operation(left.Upper(), right.Lower()), operation(left.Upper(), right.Upper())};
    const auto [lower, upper] = std::minmax_element(values.begin(), values.end());
    return OutwardInterval(*lower, *upper);
}
}

template<std::floating_point T>
std::optional<Interval<T>> IntervalAdd(const Interval<T>& left, const Interval<T>& right)
{
    return detail::OutwardInterval(left.Lower() + right.Lower(), left.Upper() + right.Upper());
}

template<std::floating_point T>
std::optional<Interval<T>> IntervalSubtract(const Interval<T>& left, const Interval<T>& right)
{
    return detail::OutwardInterval(left.Lower() - right.Upper(), left.Upper() - right.Lower());
}

template<std::floating_point T>
std::optional<Interval<T>> IntervalMultiply(const Interval<T>& left, const Interval<T>& right)
{
    return detail::IntervalCornerExtrema(left, right, [](T a, T b) { return a * b; });
}

template<std::floating_point T>
std::optional<Interval<T>> IntervalDivide(const Interval<T>& numerator, const Interval<T>& denominator)
{
    if (denominator.Contains(T{}) == true)
    {
        return std::nullopt;
    }
    // 逆数を先に丸めると包含に必要な誤差が一段増えるため、各端点を直接除算します。
    return detail::IntervalCornerExtrema(numerator, denominator, [](T a, T b) { return a / b; });
}
}
