#pragma once
#include <cmath>
namespace Raven::math::tensor
{
namespace detail
{
// 6 成分表記のせん断成分（添字 3..5）に掛ける係数で、直応力成分（添字 0..2）は 1 です。
template<std::floating_point T>
constexpr DenseVector<T, 6> ShearWeights(T shearWeight)
{
    return DenseVector<T, 6>{T(1), T(1), T(1), shearWeight, shearWeight, shearWeight};
}

// 対称二階 Tensor を、せん断成分に係数を掛けた 6 成分へ変換します。非対称なら nullopt です。
template<std::floating_point T>
std::optional<DenseVector<T, 6>> ToSixComponents(const Matrix<T, 3>& value, T relativeTolerance, T shearWeight)
{
    if (IsSymmetric(value, relativeTolerance) == false)
    {
        return std::nullopt;
    }
    const DenseVector<T, 6> weights = ShearWeights(shearWeight);
    DenseVector<T, 6> result{};
    for (std::size_t component = 0; component < 6; ++component)
    {
        const std::size_t i = VoigtIndexPairs[component][0];
        const std::size_t j = VoigtIndexPairs[component][1];
        // 許容値内の非対称性は平均で吸収します（どちらか一方だけを採ると偏るため）。
        result[component] = weights[component] * ((value[i][j] + value[j][i]) / T(2));
    }
    return result;
}

// 6 成分（せん断成分に係数が掛かったもの）を対称二階 Tensor へ戻します。
template<std::floating_point T>
constexpr Matrix<T, 3> FromSixComponents(const DenseVector<T, 6>& value, T shearWeight)
{
    const DenseVector<T, 6> weights = ShearWeights(shearWeight);
    Matrix<T, 3> result{};
    for (std::size_t component = 0; component < 6; ++component)
    {
        const std::size_t i = VoigtIndexPairs[component][0];
        const std::size_t j = VoigtIndexPairs[component][1];
        const T entry = value[component] / weights[component];
        result[i][j] = entry;
        result[j][i] = entry;
    }
    return result;
}

// minor symmetry を持つ四階 Tensor を、行・列の係数を掛けた 6×6 へ変換します。
template<std::floating_point T>
std::optional<DenseMatrix<T, 6>> ToSixBySix(const Tensor4<T>& value, T relativeTolerance, T shearWeight)
{
    if (HasMinorSymmetry(value, relativeTolerance) == false)
    {
        return std::nullopt;
    }
    const DenseVector<T, 6> weights = ShearWeights(shearWeight);
    DenseMatrix<T, 6> result{};
    for (std::size_t row = 0; row < 6; ++row)
    {
        const std::size_t i = VoigtIndexPairs[row][0];
        const std::size_t j = VoigtIndexPairs[row][1];
        for (std::size_t column = 0; column < 6; ++column)
        {
            const std::size_t k = VoigtIndexPairs[column][0];
            const std::size_t l = VoigtIndexPairs[column][1];
            // 許容値内の minor 非対称性は 4 通りの平均で吸収します。
            const T average = (value(i, j, k, l) + value(j, i, k, l) + value(i, j, l, k) + value(j, i, l, k)) / T(4);
            result[row][column] = weights[row] * weights[column] * average;
        }
    }
    return result;
}

// 6×6 を minor symmetry を持つ四階 Tensor へ戻します。
template<std::floating_point T>
constexpr Tensor4<T> FromSixBySix(const DenseMatrix<T, 6>& value, T shearWeight)
{
    const DenseVector<T, 6> weights = ShearWeights(shearWeight);
    Tensor4<T> result;
    for (std::size_t row = 0; row < 6; ++row)
    {
        const std::size_t i = VoigtIndexPairs[row][0];
        const std::size_t j = VoigtIndexPairs[row][1];
        for (std::size_t column = 0; column < 6; ++column)
        {
            const std::size_t k = VoigtIndexPairs[column][0];
            const std::size_t l = VoigtIndexPairs[column][1];
            const T entry = value[row][column] / (weights[row] * weights[column]);
            result(i, j, k, l) = entry;
            result(j, i, k, l) = entry;
            result(i, j, l, k) = entry;
            result(j, i, l, k) = entry;
        }
    }
    return result;
}
}

template<std::floating_point T>
std::optional<DenseVector<T, 6>> ToVoigtStress(const Matrix<T, 3>& value, T relativeTolerance)
{
    return detail::ToSixComponents(value, relativeTolerance, T(1));
}

template<std::floating_point T>
constexpr Matrix<T, 3> FromVoigtStress(const DenseVector<T, 6>& value)
{
    return detail::FromSixComponents(value, T(1));
}

template<std::floating_point T>
std::optional<DenseVector<T, 6>> ToVoigtStrain(const Matrix<T, 3>& value, T relativeTolerance)
{
    // 工学せん断ひずみ γij = 2 εij です。
    return detail::ToSixComponents(value, relativeTolerance, T(2));
}

template<std::floating_point T>
constexpr Matrix<T, 3> FromVoigtStrain(const DenseVector<T, 6>& value)
{
    return detail::FromSixComponents(value, T(2));
}

template<std::floating_point T>
std::optional<DenseVector<T, 6>> ToMandel(const Matrix<T, 3>& value, T relativeTolerance)
{
    return detail::ToSixComponents(value, relativeTolerance, std::sqrt(T(2)));
}

template<std::floating_point T>
Matrix<T, 3> FromMandel(const DenseVector<T, 6>& value)
{
    return detail::FromSixComponents(value, std::sqrt(T(2)));
}

template<std::floating_point T>
std::optional<DenseMatrix<T, 6>> ToVoigtStiffness(const Tensor4<T>& value, T relativeTolerance)
{
    return detail::ToSixBySix(value, relativeTolerance, T(1));
}

template<std::floating_point T>
constexpr Tensor4<T> FromVoigtStiffness(const DenseMatrix<T, 6>& value)
{
    return detail::FromSixBySix(value, T(1));
}

template<std::floating_point T>
std::optional<DenseMatrix<T, 6>> ToMandelStiffness(const Tensor4<T>& value, T relativeTolerance)
{
    return detail::ToSixBySix(value, relativeTolerance, std::sqrt(T(2)));
}

template<std::floating_point T>
Tensor4<T> FromMandelStiffness(const DenseMatrix<T, 6>& value)
{
    return detail::FromSixBySix(value, std::sqrt(T(2)));
}

template<Raven::math::detail::VectorElement T>
constexpr DenseVector<T, 9> FlattenNine(const Matrix<T, 3>& value)
{
    DenseVector<T, 9> result{};
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result[3 * i + j] = value[i][j];
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T>
constexpr Matrix<T, 3> UnflattenNine(const DenseVector<T, 9>& value)
{
    Matrix<T, 3> result{};
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result[i][j] = value[3 * i + j];
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T>
constexpr DenseMatrix<T, 9> ToNineByNine(const Tensor4<T>& value)
{
    // 行優先格納では Cijkl の線形位置が 9 (3i + j) + (3k + l) なので、そのまま 9×9 の行優先配置になります。
    DenseMatrix<T, 9> result{};
    for (std::size_t row = 0; row < 9; ++row)
    {
        for (std::size_t column = 0; column < 9; ++column)
        {
            result[row][column] = value.m_Values[row * 9 + column];
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T>
constexpr Tensor4<T> FromNineByNine(const DenseMatrix<T, 9>& value)
{
    Tensor4<T> result;
    for (std::size_t row = 0; row < 9; ++row)
    {
        for (std::size_t column = 0; column < 9; ++column)
        {
            result.m_Values[row * 9 + column] = value[row][column];
        }
    }
    return result;
}
}
