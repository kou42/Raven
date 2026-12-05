#pragma once

#include <concepts>
#include <cstddef>
#include <span>

namespace Raven::ph::numerical
{

// Apply は別領域に結果を書き、失敗を false で返す。CG の SPD 宣言は演算子が保証する。
template <typename TOperator>
concept LinearOperatorLike = requires(const TOperator& op, std::span<const double> input, std::span<double> output)
{
    { op.GetSize() } -> std::same_as<std::size_t>;
    { op.Apply(input, output) } -> std::same_as<bool>;
    { op.GetDiagonal(output) } -> std::same_as<bool>;
    { op.IsSymmetricPositiveDefinite() } -> std::same_as<bool>;
};

} // namespace Raven::ph::numerical
