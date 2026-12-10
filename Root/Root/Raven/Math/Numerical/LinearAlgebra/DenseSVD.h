#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 特異値分解の結果です（Rows >= Cols）。A = U·diag(σ)·Vᵀ を満たします。
// m_U は Rows×Cols（列が左特異ベクトル）、m_Singular は降順の特異値、m_V は Cols×Cols の直交行列です。
// σ_k = 0 に対応する m_U の列は0ベクトルのままで、直交補空間の基底は補いません。
template<std::floating_point T, std::size_t Rows, std::size_t Cols> struct SVDResult
{
    DenseMatrixRect<T, Rows, Cols> m_U{};
    DenseVector<T, Cols> m_Singular{};
    DenseMatrix<T, Cols> m_V{};
    std::size_t m_Sweeps = 0;
    bool m_Converged = false;
};

// 片側 Jacobi 法（Hestenes 法）で特異値分解を行います（Rows >= Cols）。
// AᵀA を作らずに列どうしを直交化するため、小さい特異値も相対精度よく求まります。
// 全列対の |cos| が tolerance 以下になれば収束とします。非有限成分は nullopt です。
// Rows < Cols の行列は DenseTranspose で転置してから分解し、U と V を読み替えてください。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
requires (Rows >= Cols)
[[nodiscard]] std::optional<SVDResult<T, Rows, Cols>> SingularValueDecompose(const DenseMatrixRect<T, Rows, Cols>& a, T tolerance = std::numeric_limits<T>::epsilon() * T(Rows), std::size_t maxSweeps = 64);

// 数値ランクを特異値から求めます。tolerance が負の場合は max(Rows,Cols)·ε·σ_max を閾値とします。
// 分解に失敗した場合は nullopt です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] std::optional<std::size_t> Rank(const DenseMatrixRect<T, Rows, Cols>& a, T tolerance = -1);

// Moore-Penrose 擬似逆行列 A⁺（Cols×Rows）を SVD から求めます。
// 閾値以下の特異値は0とみなして逆数を取らないため、ランク落ち行列でも最小ノルム最小二乗解 x = A⁺b を与えます。
// tolerance が負の場合は max(Rows,Cols)·ε·σ_max を閾値とします。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] std::optional<DenseMatrixRect<T, Cols, Rows>> PseudoInverse(const DenseMatrixRect<T, Rows, Cols>& a, T tolerance = -1);

// 2ノルム条件数 σ_max/σ_min を返します。σ_min=0 なら +∞、分解に失敗した場合は NaN です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] T ConditionNumber2(const DenseMatrixRect<T, Rows, Cols>& a);
}
#include "Raven/Math/Numerical/LinearAlgebra/DenseSVD.inl"
