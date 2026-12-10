#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// QR 分解の結果です。A = Q·R で、Q は Rows×Rows の直交行列、R は Rows×Cols の上三角行列です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols> struct QRResult
{
    DenseMatrix<T, Rows> m_Q;
    DenseMatrixRect<T, Rows, Cols> m_R;
};

// 最小二乗解の結果です。m_ResidualNorm は ‖A·x - b‖₂ です。
template<std::floating_point T, std::size_t Cols> struct LeastSquaresResult
{
    DenseVector<T, Cols> m_Solution;
    T m_ResidualNorm = 0;
};

// Householder 変換による QR 分解です（Rows >= Cols）。
// Gram-Schmidt 法と異なり、条件数の悪い行列でも Q の直交性が丸め誤差の範囲で保たれます。
// R の対角成分の符号は正規化しません。非有限成分を含む場合は nullopt です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
requires (Rows >= Cols)
[[nodiscard]] std::optional<QRResult<T, Rows, Cols>> QRDecompose(const DenseMatrixRect<T, Rows, Cols>& a);

// QR 分解で min‖A·x - b‖₂ を解きます（Rows >= Cols）。
// 正規方程式 AᵀA·x = Aᵀb を作らないため、条件数の二乗化を避けられます。
// |R_ii| が tolerance 以下の列がある（列フルランクでない）場合は nullopt です。その場合は PseudoInverse を使ってください。
// tolerance が負の場合は max(Rows,Cols)·ε·max|R_ii| を用います。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
requires (Rows >= Cols)
[[nodiscard]] std::optional<LeastSquaresResult<T, Cols>> LeastSquares(const DenseMatrixRect<T, Rows, Cols>& a, const DenseVector<T, Rows>& b, T tolerance = -1);
}
#include "Raven/Math/Numerical/LinearAlgebra/DenseQR.inl"
