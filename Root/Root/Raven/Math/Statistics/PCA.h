#pragma once

#include "Raven/Math/MathMatrix.h"

#include <limits>
#include <optional>
#include <span>

namespace Raven::math
{
template<std::floating_point T>
struct PCAResult
{
    Vector<T, 3> m_Centroid;
    Vector<T, 3> m_Variances;
    Matrix<T, 3> m_Axes; // 降順の分散に対応する右手系の列ベクトル。
    std::size_t m_Rank;
};

template<std::floating_point T>
struct PlaneFitResult
{
    Vector<T, 3> m_Point;
    Vector<T, 3> m_Normal;
};

template<std::floating_point T>
struct PCAOrientedBox
{
    Vector<T, 3> m_Center;
    Matrix<T, 3> m_Axes;
    Vector<T, 3> m_HalfExtents;
};

// 母共分散（1/N）を求めます。空、非有限、表現範囲外の結果は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> CovarianceMatrix(std::span<const Vector<T, 3>> points);

// 重複固有値に対応する軸には一意性がありません。tolerance は相対閾値です。
template<std::floating_point T>
[[nodiscard]] std::optional<PCAResult<T>> PrincipalComponentAnalysis(
    std::span<const Vector<T, 3>> points, T tolerance = T{8} * std::numeric_limits<T>::epsilon());

// 最小分散の方向が一意で、点群の数値ランクが2以上の場合だけ平面を返します。
template<std::floating_point T>
[[nodiscard]] std::optional<PlaneFitResult<T>> FitPlanePCA(
    std::span<const Vector<T, 3>> points, T tolerance = T{8} * std::numeric_limits<T>::epsilon());

// PCA 軸に投影した各成分の範囲から、厚みがゼロの場合も含めて箱を求めます。
template<std::floating_point T>
[[nodiscard]] std::optional<PCAOrientedBox<T>> FitOrientedBoxPCA(
    std::span<const Vector<T, 3>> points, T tolerance = T{8} * std::numeric_limits<T>::epsilon());
}

#include "Raven/Math/Statistics/PCA.inl"
