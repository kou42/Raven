#pragma once
#include <array>
#include <concepts>
#include <cmath>
#include <cstddef>
#include <optional>
#include <algorithm>
#include <limits>
namespace Raven::math
{
// 固定サイズの密行列・密ベクトルです。行優先で a[行][列] と参照します。
// サイズはコンパイル時定数であり、全演算は動的確保を行いません。大規模・疎行列は Physics/Numerical/Linear の責務です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
using DenseMatrixRect = std::array<std::array<T, Cols>, Rows>;

template<std::floating_point T, std::size_t N>
using DenseMatrix = DenseMatrixRect<T, N, N>;

template<std::floating_point T, std::size_t N>
using DenseVector = std::array<T, N>;

// 正方行列の対角成分の和を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] T Trace(const DenseMatrix<T, N>& a);

// 行列の Frobenius ノルムを hypot による累積で求めます。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] T FrobeniusNorm(const DenseMatrixRect<T, Rows, Cols>& a);

// 行列の1ノルム（列ごとの絶対値和の最大値）です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] T Norm1(const DenseMatrixRect<T, Rows, Cols>& a);

// 行列の無限大ノルム（行ごとの絶対値和の最大値）です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] T NormInfinity(const DenseMatrixRect<T, Rows, Cols>& a);

// ベクトルの内積です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] T DenseDot(const DenseVector<T, N>& a, const DenseVector<T, N>& b);

// ベクトルの2ノルムです。最大絶対値で正規化してから二乗和を取るため、中間結果の overflow/underflow を避けます。
template<std::floating_point T, std::size_t N>
[[nodiscard]] T DenseNorm2(const DenseVector<T, N>& a);

// 単位行列を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] DenseMatrix<T, N> DenseIdentity();

// 転置行列を返します。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] DenseMatrixRect<T, Cols, Rows> DenseTranspose(const DenseMatrixRect<T, Rows, Cols>& a);

// 行列とベクトルの積 a·x です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] DenseVector<T, Rows> DenseMultiply(const DenseMatrixRect<T, Rows, Cols>& a, const DenseVector<T, Cols>& x);

// 行列積 a·b です。
template<std::floating_point T, std::size_t Rows, std::size_t Inner, std::size_t Cols>
[[nodiscard]] DenseMatrixRect<T, Rows, Cols> DenseMultiply(const DenseMatrixRect<T, Rows, Inner>& a, const DenseMatrixRect<T, Inner, Cols>& b);

template<std::floating_point T, std::size_t N> struct LUResult
{
    DenseMatrix<T, N> m_Factors;
    std::array<std::size_t, N> m_Permutation;
    int m_Sign = 1;
};

// 部分ピボット付き LU 分解を行います。絶対ピボット許容値以下なら失敗します。
// m_Factors は対角より下に単位下三角行列 L（対角の1は省略）、対角以上に上三角行列 U を格納し、P·A = L·U です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<LUResult<T, N>> LUDecompose(DenseMatrix<T, N> a, T tolerance = 0);

// LU 分解済み行列から前進・後退代入で連立方程式を解きます。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<std::array<T, N>> LUSolve(const LUResult<T, N>& lu, const std::array<T, N>& b);

// 部分ピボット付き消去法で Ax=b を解きます。特異行列は nullopt です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<std::array<T, N>> GaussianElimination(const DenseMatrix<T, N>& a, const std::array<T, N>& b, T tolerance = 0);

// 部分ピボット付き消去で行列式を計算します。
// 正確に0のピボットが現れた特異行列は 0 を返します。非有限成分を含む場合や途中で溢れた場合は nullopt です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<T> Determinant(const DenseMatrix<T, N>& a);

// LU 分解から逆行列を求めます。ピボットが tolerance 以下の場合は nullopt です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<DenseMatrix<T, N>> DenseInverse(const DenseMatrix<T, N>& a, T tolerance = 0);

// 1ノルム条件数 ‖A‖₁‖A⁻¹‖₁ を逆行列から求めます。特異行列は +∞ です。
// 逆行列を明示的に作るため O(N³) で、推定ではなく（丸め誤差の範囲で）厳密な値です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] T ConditionNumber1(const DenseMatrix<T, N>& a);

// 対称正定値行列を LL^T に分解します。非対称・非正定値は nullopt です。
// 対称性は成分の完全一致で判定するため、計算で作った行列は事前に (A+Aᵀ)/2 で対称化してください。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<DenseMatrix<T, N>> Cholesky(const DenseMatrix<T, N>& a);

// Cholesky 因子 L から L·Lᵀ·x = b を解きます。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<std::array<T, N>> CholeskySolve(const DenseMatrix<T, N>& l, const std::array<T, N>& b);

// LDLᵀ 分解の結果です。m_Lower は単位下三角行列、m_Diagonal は D の対角成分です。
template<std::floating_point T, std::size_t N> struct LDLTResult
{
    DenseMatrix<T, N> m_Lower;
    std::array<T, N> m_Diagonal;
};

// 対称行列をピボットなしで LDLᵀ に分解します。平方根を使わないため、正定値でない対称行列（不定値）も扱えます。
// ピボットなしのため、|D_k| が tolerance 以下になると失敗（nullopt）します。非対称行列も nullopt です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<LDLTResult<T, N>> LDLTDecompose(const DenseMatrix<T, N>& a, T tolerance = 0);

// LDLᵀ 分解から L·D·Lᵀ·x = b を解きます。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<std::array<T, N>> LDLTSolve(const LDLTResult<T, N>& ldlt, const std::array<T, N>& b);
}
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.inl"
