#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct ScaledPointCloud
{
    T m_Scale;
    Vector<T, 3> m_Origin;
    Vector<T, 3> m_MeanOffset;
};

template<std::floating_point T>
std::optional<ScaledPointCloud<T>> ComputeScaledPointCloud(std::span<const Vector<T, 3>> points)
{
    if (points.empty() == true)
    {
        return std::nullopt;
    }
    T scale{};
    for (const auto& point : points)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            if (std::isfinite(point[axis]) == false)
            {
                return std::nullopt;
            }
            scale = std::max(scale, std::abs(point[axis]));
        }
    }
    if (scale == T{})
    {
        scale = T{1};
    }
    else
    {
        // 2 のべきによる除算は、正規化できる範囲で座標の仮数を丸めません。
        int exponent = 0;
        std::frexp(scale, &exponent);
        scale = std::ldexp(T{1}, exponent - 1);
    }

    // 先頭点からの変位で中心化し、遠い原点への平行移動で小さい広がりが失われにくくします。
    const auto origin = points.front() / scale;
    Vector<T, 3> mean;
    std::size_t count = 0;
    for (const auto& point : points)
    {
        ++count;
        const auto offset = point / scale - origin;
        mean += (offset - mean) / static_cast<T>(count);
    }
    return ScaledPointCloud<T>{scale, origin, mean};
}

template<std::floating_point T>
Vector<T, 3> CenterScaledPoint(const Vector<T, 3>& point, const ScaledPointCloud<T>& cloud)
{
    return (point / cloud.m_Scale - cloud.m_Origin) - cloud.m_MeanOffset;
}

template<std::floating_point T>
Matrix<T, 3> ScaledCovariance(
    std::span<const Vector<T, 3>> points, const ScaledPointCloud<T>& cloud)
{
    Matrix<T, 3> covariance;
    for (const auto& point : points)
    {
        const auto delta = CenterScaledPoint(point, cloud);
        covariance = covariance + OuterProduct(delta, delta);
    }
    return covariance * (T{1} / static_cast<T>(points.size()));
}
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> CovarianceMatrix(std::span<const Vector<T, 3>> points)
{
    const auto cloud = detail::ComputeScaledPointCloud(points);
    if (cloud.has_value() == false)
    {
        return std::nullopt;
    }
    const auto covariance = detail::ScaledCovariance(points, *cloud) * cloud->m_Scale * cloud->m_Scale;
    for (const auto& row : covariance.m)
    {
        for (const T value : row)
        {
            if (std::isfinite(value) == false)
            {
                return std::nullopt;
            }
        }
    }
    return covariance;
}

template<std::floating_point T>
std::optional<PCAResult<T>> PrincipalComponentAnalysis(
    std::span<const Vector<T, 3>> points, T tolerance)
{
    if (std::isfinite(tolerance) == false || tolerance <= T{} || tolerance >= T{1})
    {
        return std::nullopt;
    }
    const auto cloud = detail::ComputeScaledPointCloud(points);
    if (cloud.has_value() == false)
    {
        return std::nullopt;
    }
    const auto eigen = JacobiEigenvalue(ToDense(detail::ScaledCovariance(points, *cloud)), tolerance);
    if (eigen.has_value() == false || eigen->m_Converged == false)
    {
        return std::nullopt;
    }
    PCAResult<T> result{(cloud->m_Origin + cloud->m_MeanOffset) * cloud->m_Scale, {}, {}, 0};
    const T cutoff = std::max(T{}, eigen->m_Values[2]) * tolerance;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        const T variance = std::max(T{}, eigen->m_Values[2 - axis]);
        result.m_Variances[axis] = variance * cloud->m_Scale * cloud->m_Scale;
        if (std::isfinite(result.m_Variances[axis]) == false || std::isfinite(result.m_Centroid[axis]) == false)
        {
            return std::nullopt;
        }
        if (variance > cutoff)
        {
            ++result.m_Rank;
        }
        for (std::size_t row = 0; row < 3; ++row)
        {
            result.m_Axes.m[row][axis] = eigen->m_Vectors[row][2 - axis];
        }
    }
    if (result.m_Axes.Determinant() < T{})
    {
        for (auto& row : result.m_Axes.m)
        {
            row[2] = -row[2];
        }
    }
    return result;
}

template<std::floating_point T>
std::optional<PlaneFitResult<T>> FitPlanePCA(std::span<const Vector<T, 3>> points, T tolerance)
{
    const auto pca = PrincipalComponentAnalysis(points, tolerance);
    if (pca.has_value() == false || pca->m_Rank < 2 ||
        pca->m_Variances[1] - pca->m_Variances[2] <= pca->m_Variances[0] * tolerance)
    {
        return std::nullopt;
    }
    return PlaneFitResult<T>{pca->m_Centroid, pca->m_Axes.Column(2)};
}

template<std::floating_point T>
std::optional<PCAOrientedBox<T>> FitOrientedBoxPCA(std::span<const Vector<T, 3>> points, T tolerance)
{
    const auto pca = PrincipalComponentAnalysis(points, tolerance);
    if (pca.has_value() == false)
    {
        return std::nullopt;
    }
    const auto projection = pca->m_Axes.Transposed();
    // 先頭点を箱の原点に使うことで、丸め済み重心との差を各点で取り直す必要がありません。
    const auto origin = points.front();
    Vector<T, 3> lower;
    auto upper = lower;
    for (const auto& point : points)
    {
        const auto local = projection * (point - origin);
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            if (std::isfinite(local[axis]) == false)
            {
                return std::nullopt;
            }
            lower[axis] = std::min(lower[axis], local[axis]);
            upper[axis] = std::max(upper[axis], local[axis]);
        }
    }
    const auto center = origin + pca->m_Axes * (lower * T{0.5} + upper * T{0.5});
    const auto extents = upper * T{0.5} - lower * T{0.5};
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        if (std::isfinite(center[axis]) == false || std::isfinite(extents[axis]) == false)
        {
            return std::nullopt;
        }
    }
    return PCAOrientedBox<T>{center, pca->m_Axes, extents};
}
}
