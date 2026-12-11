#pragma once

#include "Raven/Math/Sampling/LowDiscrepancy.h"

#include <optional>

namespace Raven::math
{
// Sobol の32ビットを上位桁から走査し、seed・次元・接頭辞に応じて各二分木ノードを置換します。
// 同一 seed で再現し、戻り値は [0,1)。範囲外の次元は失敗です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> OwenScrambledSobol(
    std::uint32_t index, std::uint32_t dimension, std::uint32_t seed);

// a,b はサンプル数を掛けた有限な非負密度。戻り値は戦略 a の重みです。
// 両戦略とも密度ゼロなら重み0。Power は指数2を使います。
template<std::floating_point T>
[[nodiscard]] std::optional<T> MisBalanceWeight(T a, T b);

template<std::floating_point T>
[[nodiscard]] std::optional<T> MisPowerWeight(T a, T b);
}

#include "Raven/Math/Sampling/Scrambling.inl"
