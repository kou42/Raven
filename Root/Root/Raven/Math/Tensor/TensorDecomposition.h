#pragma once
#include "Raven/Math/MathMatrix.h"
#include <concepts>
#include <cstddef>
#include <limits>

// Geometry / Tensor ロードマップ T06（対称・反対称分解）と T07（体積・偏差分解）です。
//
// 規約:
// - 二階 Tensor は既存の Matrix<T, N>（行優先 m[i][j] = Aij）で表します（ロードマップ「0〜2階は既存 Matrix を優先」）。
// - sym(A) = (A + Aᵀ) / 2、skew(A) = (A − Aᵀ) / 2、A = sym(A) + skew(A) です。
// - sph(A) = tr(A) I / N、dev(A) = A − sph(A) です。N は行列の次元で、3 次元では体積成分・偏差成分に相当します。
// - 2 での除算・N での除算が必要なため、要素型は整数以外の VectorElement（float / double / Dual など）です。
// - 許容値付きの判定（IsSymmetric / IsSkew）は浮動小数点のみで、相対許容値は成分の最大絶対値に対する比です。
namespace Raven::math::tensor
{
// 2 や N で割る演算に使える要素型です（整数では切り捨てで分解が成り立たないため除外します）。
template<class T>
concept FractionalElement = Raven::math::detail::VectorElement<T> && (std::integral<T> == false);

// 対称部分と反対称部分です。
template<FractionalElement T, std::size_t N>
struct SymmetricSkewParts
{
    Matrix<T, N> m_Symmetric{};
    Matrix<T, N> m_Skew{};
};

// 球（体積）部分と偏差部分です。
template<FractionalElement T, std::size_t N>
struct SphericalDeviatoricParts
{
    Matrix<T, N> m_Spherical{};
    Matrix<T, N> m_Deviatoric{};
};

// 許容値付き判定の既定の相対許容値です（機械イプシロンの 16 倍）。
template<std::floating_point T>
[[nodiscard]] constexpr T DefaultTensorTolerance() noexcept;

// sym(A) = (A + Aᵀ) / 2 です。
template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr Matrix<T, N> Symmetric(const Matrix<T, N>& value);

// skew(A) = (A − Aᵀ) / 2 です。
template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr Matrix<T, N> Skew(const Matrix<T, N>& value);

template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr SymmetricSkewParts<T, N> DecomposeSymmetricSkew(const Matrix<T, N>& value);

// |Aij − Aji| <= relativeTolerance × max|Akl| なら true です。非有限成分を含めば false です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] bool IsSymmetric(const Matrix<T, N>& value, T relativeTolerance = DefaultTensorTolerance<T>());

// |Aij + Aji| <= relativeTolerance × max|Akl|（対角は |2Aii|）なら true です。非有限成分を含めば false です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] bool IsSkew(const Matrix<T, N>& value, T relativeTolerance = DefaultTensorTolerance<T>());

// sph(A) = tr(A) I / N です。
template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr Matrix<T, N> Spherical(const Matrix<T, N>& value);

// dev(A) = A − tr(A) I / N です。tr(dev(A)) = 0 です。
template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr Matrix<T, N> Deviatoric(const Matrix<T, N>& value);

template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr SphericalDeviatoricParts<T, N> DecomposeSphericalDeviatoric(const Matrix<T, N>& value);
}

#include "Raven/Math/Tensor/TensorDecomposition.inl"
