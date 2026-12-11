#pragma once
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathVector.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>

// Geometry / Tensor ロードマップ T01: 固定次元・固定階数の Tensor 型と格納規約です。
//
// 規約:
// - Tensor<T, E0, E1, ..., E(r-1)> は階数 r（1 以上）、第 k 軸の次元 Ek（1 以上）の Tensor です。
// - 成分は行優先（最後の添字が最も速く変わる順）で std::array に格納します。
//   線形位置 = Σk ik × stride_k、stride_(r-1) = 1、stride_k = stride_(k+1) × E(k+1) です。
//   Matrix<T, R, C>（m[行][列]）の成分 (i, j) と Tensor<T, R, C> の成分 (i, j) は同じ線形位置になります。
// - 既定構築で全成分を値初期化（T{}、数値型ではゼロ）します。
// - 範囲外の添字は契約違反で、operator() / operator[] / LinearIndex / MultiIndex は Matrix・Vector と同じく assert で検出します。
//   範囲外を値として扱いたい場合は Contains / TryAt を使います。
// - 0〜2 階は既存のスカラー・Vector・Matrix を優先します。Tensor との相互変換は ToTensor / ToVector / ToMatrix で明示的に行い、
//   暗黙変換は用意しません（同じ値を 2 つの型で持つことによる取り違えを避けるため）。
// - 任意階数（実行時に階数が決まる）Tensor は T1 では提供しません。
//
// 名前空間 Raven::math::tensor に置くのは、既存の HadamardProduct（Matrix）や FrobeniusNorm（DenseMatrixRect）など
// Raven::math の同名関数とのオーバーロード解決の混乱を避けるためです。
namespace Raven::math::tensor
{
template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
struct Tensor
{
    using ValueType = T;
    // 多重添字です。第 k 要素が第 k 軸の添字です。
    using Index = std::array<std::size_t, sizeof...(Extents)>;

    static constexpr std::size_t Rank = sizeof...(Extents);
    static constexpr std::size_t Size = (Extents * ...);
    static constexpr Index Shape{Extents...};

    // 行優先格納の成分です。
    std::array<T, Size> m_Values{};

    constexpr Tensor() = default;

    // 行優先の並びで全成分を与えて構築します。
    explicit constexpr Tensor(const std::array<T, Size>& values);

    // 全成分を value にした Tensor を返します。
    [[nodiscard]] static constexpr Tensor Filled(const T& value);

    // 第 Axis 軸の次元です。範囲外の Axis はコンパイルエラーです。
    // 自明なアクセサのためクラス内で定義します（制約付きメンバーテンプレートのクラス外定義で clang 18 が異常終了したため）。
    template<std::size_t Axis>
        requires (Axis < sizeof...(Extents))
    [[nodiscard]] static constexpr std::size_t Extent() noexcept
    {
        return Shape[Axis];
    }

    // 第 axis 軸の線形格納での刻み幅です。
    [[nodiscard]] static constexpr std::size_t Stride(std::size_t axis);

    // 全軸の添字が範囲内なら true です。
    [[nodiscard]] static constexpr bool Contains(const Index& index) noexcept;

    // 多重添字を線形位置へ変換します。範囲外は assert します。
    [[nodiscard]] static constexpr std::size_t LinearIndex(const Index& index);

    // 線形位置を多重添字へ変換します。linear >= Size は assert します。
    [[nodiscard]] static constexpr Index MultiIndex(std::size_t linear);

    // 成分参照です。添字の数が Rank と一致しなければコンパイルエラー（本体の static_assert）、範囲外は assert します。
    // 添字数を requires 句にしないのは、制約付きメンバーテンプレートのクラス外定義で clang 18 が異常終了したためです。
    template<std::integral... TIndices>
    [[nodiscard]] constexpr T& operator()(TIndices... indices);

    template<std::integral... TIndices>
    [[nodiscard]] constexpr const T& operator()(TIndices... indices) const;

    [[nodiscard]] constexpr T& operator[](const Index& index);
    [[nodiscard]] constexpr const T& operator[](const Index& index) const;

    // 範囲内なら成分の値、範囲外なら nullopt を返します。
    [[nodiscard]] constexpr std::optional<T> TryAt(const Index& index) const;

    [[nodiscard]] constexpr bool operator==(const Tensor& other) const = default;
};

// 二階・四階 Tensor の別名です（3 次元）。
template<Raven::math::detail::VectorElement T>
using Tensor2 = Tensor<T, 3, 3>;
template<Raven::math::detail::VectorElement T>
using Tensor4 = Tensor<T, 3, 3, 3, 3>;

namespace detail
{
// Shape 配列から Tensor 型を作ります。N == 0（全軸が縮約された）の場合はスカラー T です。
template<class T, std::size_t N, std::array<std::size_t, N> Shape>
struct ShapedTensorImpl
{
    template<std::size_t... K>
    static auto Make(std::index_sequence<K...>) -> Tensor<T, Shape[K]...>;

    using type = decltype(Make(std::make_index_sequence<N>{}));
};

template<class T, std::size_t N, std::array<std::size_t, N> Shape>
using ShapedTensor = typename std::conditional_t<N == 0, std::type_identity<T>, ShapedTensorImpl<T, N, Shape>>::type;

// 任意の Shape で多重添字を行優先の線形位置へ変換します（範囲は呼び出し側が保証します）。
template<std::size_t N>
[[nodiscard]] constexpr std::size_t LinearIndexOf(const std::array<std::size_t, N>& shape, const std::array<std::size_t, N>& index) noexcept;

// 任意の Shape で線形位置を多重添字へ変換します。
template<std::size_t N>
[[nodiscard]] constexpr std::array<std::size_t, N> MultiIndexOf(const std::array<std::size_t, N>& shape, std::size_t linear) noexcept;
}

// Vector<T, N> と同じ成分の一階 Tensor を返します。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Tensor<T, N> ToTensor(const Vector<T, N>& value);

// Matrix<T, R, C> と同じ成分（(i, j) = m[i][j]）の二階 Tensor を返します。
template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] constexpr Tensor<T, Rows, Cols> ToTensor(const Matrix<T, Rows, Cols>& value);

// 一階 Tensor を Vector に戻します。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> ToVector(const Tensor<T, N>& value);

// 二階 Tensor を Matrix に戻します。
template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] constexpr Matrix<T, Rows, Cols> ToMatrix(const Tensor<T, Rows, Cols>& value);
}

#include "Raven/Math/Tensor/Tensor.inl"
