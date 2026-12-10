#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 反復解法に共通の停止条件です。
// m_Tolerance は相対残差 ‖b - A·x‖₂ / ‖b‖₂ の許容値です（b = 0 の場合は ‖A·x‖₂ を絶対残差として比較します）。
template<std::floating_point T> struct IterativeSolveOptions
{
    T m_Tolerance = std::numeric_limits<T>::epsilon() * T(1024);
    std::size_t m_MaxIterations = 1000;
};

// 反復解法に共通の結果です。m_Converged が false の場合も最後の反復値を m_Solution に格納します。
// m_RelativeResidual は漸化式ではなく、終了時に b - A·x を直接計算した値です。
template<std::floating_point T, std::size_t N> struct IterativeSolveResult
{
    DenseVector<T, N> m_Solution{};
    T m_RelativeResidual = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    bool m_Converged = false;
};

// 対角成分の逆数を掛ける Jacobi 前処理です。PCG の前処理として渡します。
template<std::floating_point T, std::size_t N> struct JacobiPreconditioner
{
    DenseVector<T, N> m_InverseDiagonal{};

    // z = D⁻¹·r を返します。
    [[nodiscard]] DenseVector<T, N> operator()(const DenseVector<T, N>& r) const;
};

// 対角成分から Jacobi 前処理を作ります。対角成分に0または非有限値があれば nullopt です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<JacobiPreconditioner<T, N>> MakeJacobiPreconditioner(const DenseMatrix<T, N>& a);

// Jacobi 法で A·x = b を解きます。狭義対角優位行列などで収束します。収束の前提は検査しません。
// 対角成分に0がある場合は反復を行わず非収束を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] IterativeSolveResult<T, N> SolveJacobi(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, const IterativeSolveOptions<T>& options = {});

// Gauss-Seidel 法で A·x = b を解きます。更新済みの成分を即座に使うため、多くの場合 Jacobi 法より速く収束します。
// 狭義対角優位行列・対称正定値行列で収束します。対角成分に0がある場合は非収束を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] IterativeSolveResult<T, N> SolveGaussSeidel(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, const IterativeSolveOptions<T>& options = {});

// 共役勾配法で対称正定値行列の A·x = b を解きます。正定値性は検査しませんが、
// 探索方向で pᵀAp <= 0 となった場合は前提違反として非収束を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] IterativeSolveResult<T, N> SolveConjugateGradient(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, const IterativeSolveOptions<T>& options = {});

// 前処理付き共役勾配法です。preconditioner(r) は M⁻¹·r（M は対称正定値な A の近似）を返す callable です。
// rᵀz <= 0 となった場合は前処理が正定値でないとみなして非収束を返します。
template<std::floating_point T, std::size_t N, class TPreconditioner>
[[nodiscard]] IterativeSolveResult<T, N> SolvePreconditionedConjugateGradient(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, TPreconditioner&& preconditioner, const IterativeSolveOptions<T>& options = {});
}
#include "Raven/Math/Numerical/LinearAlgebra/DenseIterativeSolver.inl"
