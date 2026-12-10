#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/PolarDecomposition.h"
#include "Raven/Math/Statistics/PCA.h"

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
std::optional<PointAlignmentResult<T>> AlignPointClouds(
    std::span<const Vector<T, 3>> source, std::span<const Vector<T, 3>> target,
    T tolerance, bool requiresProperRotation)
{
    if (source.size() != target.size())
    {
        return std::nullopt;
    }
    const auto sourceCloud = ComputeScaledPointCloud(source);
    const auto targetCloud = ComputeScaledPointCloud(target);
    if (sourceCloud.has_value() == false || targetCloud.has_value() == false)
    {
        return std::nullopt;
    }
    // 逐点で target·sourceᵀ を加算すると、得られた行列が source から target へ作用します。
    Matrix<T, 3> crossCovariance;
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        const auto from = CenterScaledPoint(source[i], *sourceCloud);
        const auto to = CenterScaledPoint(target[i], *targetCloud);
        crossCovariance = crossCovariance + OuterProduct(to, from);
    }

    const auto factors = ComputePolarFactors(crossCovariance, tolerance);
    if (factors.has_value() == false)
    {
        return std::nullopt;
    }
    const auto orthogonal = ComposeOrthogonalFactor(*factors, requiresProperRotation);
    const T scale = std::max(sourceCloud->m_Scale, targetCloud->m_Scale);
    const T sourceRatio = sourceCloud->m_Scale / scale;
    const T targetRatio = targetCloud->m_Scale / scale;
    const auto originDelta = targetCloud->m_Origin * targetRatio -
        orthogonal.m_Rotation * (sourceCloud->m_Origin * sourceRatio);
    const auto offsetDelta = targetCloud->m_MeanOffset * targetRatio -
        orthogonal.m_Rotation * (sourceCloud->m_MeanOffset * sourceRatio);
    const auto translation = (originDelta + offsetDelta) * scale;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        if (std::isfinite(translation[axis]) == false)
        {
            return std::nullopt;
        }
    }
    return PointAlignmentResult<T>{orthogonal.m_Rotation, translation, orthogonal.m_Rank};
}
}

template<std::floating_point T>
std::optional<PointAlignmentResult<T>> OrthogonalProcrustes(
    std::span<const Vector<T, 3>> source, std::span<const Vector<T, 3>> target, T tolerance)
{
    return detail::AlignPointClouds(source, target, tolerance, false);
}

template<std::floating_point T>
std::optional<PointAlignmentResult<T>> Kabsch(
    std::span<const Vector<T, 3>> source, std::span<const Vector<T, 3>> target, T tolerance)
{
    return detail::AlignPointClouds(source, target, tolerance, true);
}
}
