#pragma once

#include "Raven/Math/MathMatrix.h"

#include <limits>
#include <optional>
#include <span>

namespace Raven::math
{
template<std::floating_point T>
struct PointAlignmentResult
{
    Matrix<T, 3> m_Orthogonal;
    Vector<T, 3> m_Translation;
    std::size_t m_Rank;
};

// 対応点の二乗距離の和を最小にする Q と t を返します。target ≈ Q·source + t です。
// Q は反転を含められます。ランク落ちで解が非一意なときも数値ランクと選んだ解を返します。
// 点数不一致、空点群、非有限入力、非収束、または表現範囲外の並進は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<PointAlignmentResult<T>> OrthogonalProcrustes(
    std::span<const Vector<T, 3>> source, std::span<const Vector<T, 3>> target,
    T tolerance = T{8} * std::numeric_limits<T>::epsilon());

// OrthogonalProcrustes と同じ入力で、行列式 +1 の回転に制約します。
template<std::floating_point T>
[[nodiscard]] std::optional<PointAlignmentResult<T>> Kabsch(
    std::span<const Vector<T, 3>> source, std::span<const Vector<T, 3>> target,
    T tolerance = T{8} * std::numeric_limits<T>::epsilon());
}

#include "Raven/Math/Statistics/PointAlignment.inl"
