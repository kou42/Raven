#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 冪乗法の結果です。m_Vector は2ノルム1に正規化した固有ベクトルの近似です。
// m_Residual は ‖A·v - λ·v‖₂ / max(|λ|, 最小正規化数) の相対残差です。
template<std::floating_point T, std::size_t N> struct EigenPairResult
{
    T m_Value = std::numeric_limits<T>::quiet_NaN();
    DenseVector<T, N> m_Vector{};
    T m_Residual = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    bool m_Converged = false;
};

// 対称行列の固有値分解の結果です。m_Values は昇順、m_Vectors の第 k 列が m_Values[k] の正規化固有ベクトルです。
// A = V·diag(λ)·Vᵀ を満たします。
template<std::floating_point T, std::size_t N> struct SymmetricEigenResult
{
    DenseVector<T, N> m_Values{};
    DenseMatrix<T, N> m_Vectors{};
    std::size_t m_Sweeps = 0;
    bool m_Converged = false;
};

// 冪乗法で絶対値最大の固有値と固有ベクトルを求めます。
// 固有値は Rayleigh 商 vᵀAv で推定します。絶対値最大の固有値が複数（例: ±λ）ある場合は収束しません。
// 初期ベクトルが0、または反復中に A·v が0になった場合は非収束を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] EigenPairResult<T, N> PowerIteration(const DenseMatrix<T, N>& a, const DenseVector<T, N>& initial, T tolerance, std::size_t limit = 1000);

// 巡回 Jacobi 法で対称行列の全固有値・固有ベクトルを求めます。
// 非対角成分の Frobenius ノルムが tolerance·‖A‖_F 以下になれば収束とします。
// 対称性は成分の完全一致で判定し、非対称・非有限成分は nullopt です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<SymmetricEigenResult<T, N>> JacobiEigenvalue(const DenseMatrix<T, N>& a, T tolerance, std::size_t maxSweeps = 64);
}
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.inl"
