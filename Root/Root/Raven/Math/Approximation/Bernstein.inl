#pragma once

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
bool HasFiniteBernsteinCoefficients(std::span<const T> coefficients)
{
    return coefficients.empty() == false &&
        std::ranges::all_of(coefficients, [](T value) { return std::isfinite(value); });
}

template<std::floating_point T>
void ReduceBernsteinRow(std::span<T> row, T t)
{
    for (std::size_t i = 1; i < row.size(); ++i)
    {
        row[i - 1] = std::lerp(row[i - 1], row[i], t);
    }
}
}

template<std::floating_point T>
std::optional<T> EvaluateBernstein(std::span<const T> coefficients, T t)
{
    if (detail::HasFiniteBernsteinCoefficients(coefficients) == false || (T{} <= t && t <= T{1}) == false)
    {
        return std::nullopt;
    }
    std::vector<T> row(coefficients.begin(), coefficients.end());
    for (std::size_t width = row.size(); width > 1; --width)
    {
        detail::ReduceBernsteinRow(std::span{row}.first(width), t);
    }
    return row.front();
}

template<std::floating_point T>
std::optional<BernsteinSplit<T>> SplitBernstein(std::span<const T> coefficients, T t)
{
    if (detail::HasFiniteBernsteinCoefficients(coefficients) == false || (T{} <= t && t <= T{1}) == false)
    {
        return std::nullopt;
    }
    std::vector<T> row(coefficients.begin(), coefficients.end());
    BernsteinSplit<T> result{std::vector<T>(row.size()), std::vector<T>(row.size())};
    for (std::size_t width = row.size(); width > 0; --width)
    {
        result.m_Left[row.size() - width] = row.front();
        result.m_Right[width - 1] = row[width - 1];
        detail::ReduceBernsteinRow(std::span{row}.first(width), t);
    }
    return result;
}

template<std::floating_point T>
std::optional<Interval<T>> BoundBernstein(std::span<const T> coefficients, const Interval<T>& parameter)
{
    if (detail::HasFiniteBernsteinCoefficients(coefficients) == false ||
        parameter.Lower() < T{} || parameter.Upper() > T{1})
    {
        return std::nullopt;
    }
    const auto complement = IntervalSubtract(*Interval<T>::Create(T{1}, T{1}), parameter);
    const auto [lower, upper] = std::minmax_element(coefficients.begin(), coefficients.end());
    std::vector<Interval<T>> row;
    row.reserve(coefficients.size());
    for (const T value : coefficients)
    {
        row.push_back(*Interval<T>::Create(value, value));
    }
    for (std::size_t width = row.size(); width > 1; --width)
    {
        for (std::size_t i = 1; i < width; ++i)
        {
            const auto left = IntervalMultiply(row[i - 1], *complement);
            const auto right = IntervalMultiply(row[i], parameter);
            if (left.has_value() == false || right.has_value() == false)
            {
                // 中間値が有限範囲を超えても、元の Bernstein 係数の凸包は保守的な境界です。
                return Interval<T>::Create(*lower, *upper);
            }
            const auto sum = IntervalAdd(*left, *right);
            if (sum.has_value() == false)
            {
                return Interval<T>::Create(*lower, *upper);
            }
            row[i - 1] = *sum;
        }
    }
    return Interval<T>::Create(std::max(*lower, row.front().Lower()), std::min(*upper, row.front().Upper()));
}
}
