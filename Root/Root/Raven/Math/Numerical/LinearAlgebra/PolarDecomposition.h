#pragma once

#include "Raven/Math/MathMatrix.h"

#include <limits>
#include <optional>

namespace Raven::math
{
template<std::floating_point T>
struct PolarDecompositionResult
{
    Matrix<T, 3> m_Orthogonal;
    Matrix<T, 3> m_Stretch;
    std::size_t m_Rank;
};

template<std::floating_point T>
struct ClosestRotationResult
{
    Matrix<T, 3> m_Rotation;
    std::size_t m_Rank;
    bool m_HasReflectionCorrection;
};

// A ≈ Q·H。Q は直交行列（反転を含み得る）、H は対称半正定値行列です。
// tolerance は最大特異値に対する相対閾値です。零空間を座標軸から補完します。
// 非有限入力、不正な許容値、非収束または結果のオーバーフローでは nullopt を返します。
template<std::floating_point T>
[[nodiscard]] std::optional<PolarDecompositionResult<T>> PolarDecompose(
    const Matrix<T, 3>& matrix, T tolerance = T{8} * std::numeric_limits<T>::epsilon());

// 数値ランクの閾値以下をゼロとして、Frobenius 距離で最も近い SO(3) の要素を求めます。
// 反転時は最小特異値方向を補正します。
// ランク落ちや重複特異値で解が非一意な場合も、選んだ解と数値ランクを返します。
template<std::floating_point T>
[[nodiscard]] std::optional<ClosestRotationResult<T>> ClosestRotation(
    const Matrix<T, 3>& matrix, T tolerance = T{8} * std::numeric_limits<T>::epsilon());
}

#include "Raven/Math/Numerical/LinearAlgebra/PolarDecomposition.inl"
