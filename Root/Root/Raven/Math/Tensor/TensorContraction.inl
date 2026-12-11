#pragma once
namespace Raven::math::tensor
{
namespace detail
{
template<std::size_t N>
constexpr bool CanContractAxes(const std::array<std::size_t, N>& shape, std::size_t axisA, std::size_t axisB) noexcept
{
    if (axisA >= N || axisB >= N || axisA == axisB)
    {
        return false;
    }
    return shape[axisA] == shape[axisB];
}

template<std::size_t NA, std::size_t NB>
constexpr bool CanContractPair(const std::array<std::size_t, NA>& shapeA, std::size_t axisA, const std::array<std::size_t, NB>& shapeB, std::size_t axisB) noexcept
{
    if (axisA >= NA || axisB >= NB)
    {
        return false;
    }
    return shapeA[axisA] == shapeB[axisB];
}

template<std::size_t N, std::size_t M>
constexpr bool IsPermutation(const std::array<std::size_t, M>& values) noexcept
{
    if (N != M)
    {
        return false;
    }
    std::array<bool, M> isUsed{};
    for (const std::size_t value : values)
    {
        if (value >= M || isUsed[value] == true)
        {
            return false;
        }
        isUsed[value] = true;
    }
    return true;
}

template<std::size_t N>
constexpr std::array<std::size_t, (N >= 2 ? N - 2 : 0)> RemoveAxes(const std::array<std::size_t, N>& values, std::size_t axisA, std::size_t axisB) noexcept
{
    std::array<std::size_t, (N >= 2 ? N - 2 : 0)> result{};
    std::size_t count = 0;
    for (std::size_t axis = 0; axis < N; ++axis)
    {
        if (axis == axisA || axis == axisB || count >= result.size())
        {
            continue;
        }
        result[count] = values[axis];
        ++count;
    }
    return result;
}

template<std::size_t N>
constexpr std::array<std::size_t, (N >= 1 ? N - 1 : 0)> RemoveAxis(const std::array<std::size_t, N>& values, std::size_t axis) noexcept
{
    std::array<std::size_t, (N >= 1 ? N - 1 : 0)> result{};
    std::size_t count = 0;
    for (std::size_t k = 0; k < N; ++k)
    {
        if (k == axis || count >= result.size())
        {
            continue;
        }
        result[count] = values[k];
        ++count;
    }
    return result;
}

template<std::size_t NA, std::size_t NB>
constexpr std::array<std::size_t, NA + NB> Concatenate(const std::array<std::size_t, NA>& a, const std::array<std::size_t, NB>& b) noexcept
{
    std::array<std::size_t, NA + NB> result{};
    for (std::size_t i = 0; i < NA; ++i)
    {
        result[i] = a[i];
    }
    for (std::size_t i = 0; i < NB; ++i)
    {
        result[NA + i] = b[i];
    }
    return result;
}

template<std::size_t N, std::size_t M>
constexpr std::array<std::size_t, M> PermutedShape(const std::array<std::size_t, N>& shape, const std::array<std::size_t, M>& permutation) noexcept
{
    std::array<std::size_t, M> result{};
    for (std::size_t k = 0; k < M; ++k)
    {
        result[k] = permutation[k] < N ? shape[permutation[k]] : 1;
    }
    return result;
}

template<std::size_t N, std::size_t M>
constexpr std::array<std::size_t, N> InversePermutedShape(const std::array<std::size_t, N>& shape, const std::array<std::size_t, M>& permutation) noexcept
{
    std::array<std::size_t, N> result{};
    result.fill(1);
    for (std::size_t k = 0; k < M && k < N; ++k)
    {
        if (permutation[k] < N)
        {
            result[permutation[k]] = shape[k];
        }
    }
    return result;
}

// 縮約の結果へ value を加えます。結果がスカラーか Tensor かで格納先が変わります。
template<class TResult, std::size_t N, class T>
constexpr void AccumulateAt(TResult& result, const std::array<std::size_t, N>& shape, const std::array<std::size_t, N>& index, const T& value)
{
    if constexpr (N == 0)
    {
        result = result + value;
    }
    else
    {
        const std::size_t linear = LinearIndexOf(shape, index);
        result.m_Values[linear] = result.m_Values[linear] + value;
    }
}

// 行優先で (rows × inner) と (inner × columns) の行列として並べた成分の積です。二重縮約で共有します。
template<class T, std::size_t Rows, std::size_t Inner, std::size_t Columns, std::size_t SizeA, std::size_t SizeB>
constexpr std::array<T, Rows * Columns> FlatMultiply(const std::array<T, SizeA>& a, const std::array<T, SizeB>& b)
{
    static_assert(SizeA == Rows * Inner && SizeB == Inner * Columns, "FlatMultiply の次元が一致しません。");
    std::array<T, Rows * Columns> result{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Columns; ++column)
        {
            T sum{};
            for (std::size_t k = 0; k < Inner; ++k)
            {
                sum = sum + a[row * Inner + k] * b[k * Columns + column];
            }
            result[row * Columns + column] = sum;
        }
    }
    return result;
}
}

template<std::size_t AxisA, std::size_t AxisB, Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (detail::CanContractAxes(std::array<std::size_t, sizeof...(Extents)>{Extents...}, AxisA, AxisB))
constexpr detail::ContractionResult<T, AxisA, AxisB, Extents...> Contract(const Tensor<T, Extents...>& value)
{
    using Source = Tensor<T, Extents...>;
    constexpr std::array<std::size_t, sizeof...(Extents)> shape{Extents...};
    constexpr auto resultShape = detail::RemoveAxes(shape, AxisA, AxisB);
    detail::ContractionResult<T, AxisA, AxisB, Extents...> result{};
    for (std::size_t linear = 0; linear < Source::Size; ++linear)
    {
        const auto index = detail::MultiIndexOf(shape, linear);
        // 縮約する 2 軸の添字が等しい成分（対角）だけを足し込みます。
        if (index[AxisA] != index[AxisB])
        {
            continue;
        }
        detail::AccumulateAt(result, resultShape, detail::RemoveAxes(index, AxisA, AxisB), value.m_Values[linear]);
    }
    return result;
}

template<std::size_t AxisA, std::size_t AxisB, Raven::math::detail::VectorElement T, std::size_t... ExtentsA, std::size_t... ExtentsB>
    requires (detail::CanContractPair(std::array<std::size_t, sizeof...(ExtentsA)>{ExtentsA...}, AxisA, std::array<std::size_t, sizeof...(ExtentsB)>{ExtentsB...}, AxisB))
constexpr detail::PairContractionResult<T, AxisA, AxisB, std::index_sequence<ExtentsA...>, std::index_sequence<ExtentsB...>> Contract(const Tensor<T, ExtentsA...>& a, const Tensor<T, ExtentsB...>& b)
{
    using SourceA = Tensor<T, ExtentsA...>;
    using SourceB = Tensor<T, ExtentsB...>;
    constexpr std::array<std::size_t, sizeof...(ExtentsA)> shapeA{ExtentsA...};
    constexpr std::array<std::size_t, sizeof...(ExtentsB)> shapeB{ExtentsB...};
    constexpr auto resultShape = detail::Concatenate(detail::RemoveAxis(shapeA, AxisA), detail::RemoveAxis(shapeB, AxisB));
    detail::PairContractionResult<T, AxisA, AxisB, std::index_sequence<ExtentsA...>, std::index_sequence<ExtentsB...>> result{};
    for (std::size_t linearA = 0; linearA < SourceA::Size; ++linearA)
    {
        const auto indexA = detail::MultiIndexOf(shapeA, linearA);
        const auto restA = detail::RemoveAxis(indexA, AxisA);
        for (std::size_t linearB = 0; linearB < SourceB::Size; ++linearB)
        {
            const auto indexB = detail::MultiIndexOf(shapeB, linearB);
            if (indexA[AxisA] != indexB[AxisB])
            {
                continue;
            }
            detail::AccumulateAt(result, resultShape, detail::Concatenate(restA, detail::RemoveAxis(indexB, AxisB)), a.m_Values[linearA] * b.m_Values[linearB]);
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr T Trace(const Tensor<T, N, N>& value)
{
    return Contract<0, 1>(value);
}

template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
constexpr Tensor<T, A, B> DoubleContract(const Tensor<T, A, B, C, D>& left, const Tensor<T, C, D>& right)
{
    // 行優先格納では Cijkl は (ij) 行 (kl) 列の (A·B)×(C·D) 行列、Xkl は長さ C·D の列なので、二重縮約は行列とベクトルの積です。
    return Tensor<T, A, B>(detail::FlatMultiply<T, A * B, C * D, 1>(left.m_Values, right.m_Values));
}

template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
constexpr Tensor<T, C, D> DoubleContract(const Tensor<T, A, B>& left, const Tensor<T, A, B, C, D>& right)
{
    return Tensor<T, C, D>(detail::FlatMultiply<T, 1, A * B, C * D>(left.m_Values, right.m_Values));
}

template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D, std::size_t E, std::size_t F>
constexpr Tensor<T, A, B, E, F> DoubleContract(const Tensor<T, A, B, C, D>& left, const Tensor<T, C, D, E, F>& right)
{
    return Tensor<T, A, B, E, F>(detail::FlatMultiply<T, A * B, C * D, E * F>(left.m_Values, right.m_Values));
}

template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
constexpr Matrix<T, A, B> DoubleContract(const Tensor<T, A, B, C, D>& left, const Matrix<T, C, D>& right)
{
    return ToMatrix(DoubleContract(left, ToTensor(right)));
}

template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
constexpr Matrix<T, C, D> DoubleContract(const Matrix<T, A, B>& left, const Tensor<T, A, B, C, D>& right)
{
    return ToMatrix(DoubleContract(ToTensor(left), right));
}

template<std::size_t... Axes, Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (detail::IsPermutation<sizeof...(Extents)>(std::array<std::size_t, sizeof...(Axes)>{Axes...}))
constexpr detail::ShapedTensor<T, sizeof...(Axes), detail::PermutedShape(std::array<std::size_t, sizeof...(Extents)>{Extents...}, std::array<std::size_t, sizeof...(Axes)>{Axes...})> Permute(const Tensor<T, Extents...>& value)
{
    constexpr std::size_t rank = sizeof...(Extents);
    constexpr std::array<std::size_t, rank> shape{Extents...};
    constexpr std::array<std::size_t, rank> axes{Axes...};
    detail::ShapedTensor<T, sizeof...(Axes), detail::PermutedShape(shape, axes)> result;
    for (std::size_t linear = 0; linear < Tensor<T, Extents...>::Size; ++linear)
    {
        const auto source = detail::MultiIndexOf(shape, linear);
        // B[i] = A[j]、j[Pk] = ik なので、ik = j[Pk] です。
        std::array<std::size_t, rank> target{};
        for (std::size_t k = 0; k < rank; ++k)
        {
            target[k] = source[axes[k]];
        }
        result[target] = value.m_Values[linear];
    }
    return result;
}

template<std::size_t... Axes, Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (detail::IsPermutation<sizeof...(Extents)>(std::array<std::size_t, sizeof...(Axes)>{Axes...}))
constexpr detail::ShapedTensor<T, sizeof...(Extents), detail::InversePermutedShape(std::array<std::size_t, sizeof...(Extents)>{Extents...}, std::array<std::size_t, sizeof...(Axes)>{Axes...})> InversePermute(const Tensor<T, Extents...>& value)
{
    constexpr std::size_t rank = sizeof...(Extents);
    constexpr std::array<std::size_t, rank> shape{Extents...};
    constexpr std::array<std::size_t, rank> axes{Axes...};
    detail::ShapedTensor<T, rank, detail::InversePermutedShape(shape, axes)> result;
    for (std::size_t linear = 0; linear < Tensor<T, Extents...>::Size; ++linear)
    {
        const auto source = detail::MultiIndexOf(shape, linear);
        // 入力 B の添字 i に対し、元の A の添字 j は j[Pk] = ik です。
        std::array<std::size_t, rank> target{};
        for (std::size_t k = 0; k < rank; ++k)
        {
            target[axes[k]] = source[k];
        }
        result[target] = value.m_Values[linear];
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Tensor<T, Cols, Rows> Transpose(const Tensor<T, Rows, Cols>& value)
{
    return Permute<1, 0>(value);
}

template<std::size_t AxisA, std::size_t AxisB, std::floating_point T, std::size_t... Extents>
    requires (detail::CanContractAxes(std::array<std::size_t, sizeof...(Extents)>{Extents...}, AxisA, AxisB))
constexpr Tensor<T, Extents...> SymmetrizeAxes(const Tensor<T, Extents...>& value)
{
    using Source = Tensor<T, Extents...>;
    Source result;
    for (std::size_t linear = 0; linear < Source::Size; ++linear)
    {
        auto swapped = Source::MultiIndex(linear);
        const std::size_t first = swapped[AxisA];
        swapped[AxisA] = swapped[AxisB];
        swapped[AxisB] = first;
        result.m_Values[linear] = (value.m_Values[linear] + value[swapped]) / T(2);
    }
    return result;
}
}
