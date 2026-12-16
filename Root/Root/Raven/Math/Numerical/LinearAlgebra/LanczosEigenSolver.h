#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/KrylovEigenSupport.h"

#include <cstdint>
#include <span>
#include <vector>

namespace Raven::math
{
// 求める固有値の端です（代数的な大小。絶対値ではありません）。
enum class LanczosTarget
{
    Largest,
    Smallest
};

template<std::floating_point T>
struct LanczosOptions
{
    LanczosTarget m_Target = LanczosTarget::Largest;
    // 基底の本数 m（射影行列の次元）。0 は min(n, max(2k + 1, 20))。n を超える値は n に切り詰めます。
    // m < n では m > k が必要です。m が大きいほど再始動が減りますが、基底の保持容量 (m + 1)·n が増えます。
    std::size_t m_BasisSize = 0;
    // 相対残差 ‖A·y − θ·y‖ / scale の許容値（scale は KrylovEigenResult を参照）。
    T m_Tolerance = std::numeric_limits<T>::epsilon() * T(1024);
    std::size_t m_MaxRestarts = 1000;
    // 開始ベクトルの seed（KrylovStartVector）。同じ seed・演算子・寸法なら結果は決定的です。
    std::uint32_t m_Seed = 1;
};

namespace detail
{
template<std::floating_point T>
struct LanczosAccess;
}

// Lanczos の作業領域です。基底 (m + 1)·n、射影行列とその固有ベクトル・作業用に m² を 3 本、Ritz 値と並べ替え用に m、
// 基底の変換用の一時領域（KrylovChunkRows·m）、真の残差の計算用に n を保持します。
// 同じか小さい寸法・基底数の再利用では割当が発生しません。1 つの workspace を複数の求解で同時に使うことは禁止です。
template<std::floating_point T>
class LanczosWorkspace
{
public:
    void Reserve(std::size_t size, std::size_t basisSize);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::LanczosAccess<T>;

    std::vector<T> m_Basis;          // V（(m + 1) 本、各 n 要素の連続配置）
    std::vector<T> m_Projected;      // T = VᵀAV（m × m、行優先）
    std::vector<T> m_Eigen;          // Jacobi 法で対角化する T の複製
    std::vector<T> m_RitzVectors;    // T の固有ベクトル S（m × m、列が固有ベクトル）
    std::vector<T> m_RitzValues;     // θ
    std::vector<T> m_Coefficients;   // Gram-Schmidt の係数
    std::vector<std::size_t> m_Order;  // 目的の端から並べた Ritz 値の添字
    std::vector<T> m_Chunk;          // KrylovTransformBasis の一時領域
    std::vector<T> m_Product;        // A·y（真の残差）
};

// 対称な A の、目的の端（代数的に最大または最小）の固有値 k 個（k = eigenvalues.size()）と固有ベクトルを求めます。
// 方式: 完全再直交化（修正 Gram-Schmidt 2 回）付き Lanczos と thick restart（Wu & Simon 2000）。
// 射影行列 T = VᵀAV（再始動後は矢じり形＋三重対角）の固有値分解には巡回 Jacobi 法を使います。
// A の対称性は呼出側の前提で検査しません。前処理・shift-invert・一般化固有値問題（A·x = λ·B·x）は対象外です。
// eigenvalues は目的の端から順（Largest は降順、Smallest は昇順）、eigenvectors は n × k で固有ベクトル i を
// [i·n, (i + 1)·n) に 2 ノルム 1 で格納します（符号は不定）。
// 制限: 1 本の開始ベクトルから作る Krylov 空間は、重複した固有空間のうち開始ベクトルの成分の方向 1 本しか含みません
// （厳密算術）。このため重複固有値は原則 1 回だけ現れ、返す k 個は「重複を除いた端から k 個」になり得ます
// （丸め誤差で残りの成分が現れる場合や、Krylov 空間が不変になって新しい方向を補った場合は重複も返します）。
// 重複を数えた端から k 個を保証するには block Lanczos が必要で、対象外です。
// k = 0 は何もせず Converged、k > n・寸法不一致・許容値が正の有限値でない・m < n かつ m ≤ k は InvalidInput です。
// Converged 以外でも、最後の Ritz 対を出力に書きます（InvalidInput と開始前の OperatorFailure を除く）。
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] KrylovEigenResult<T> SolveLanczosEigen(
    const TOperator& op, std::span<T> eigenvalues, std::span<T> eigenvectors,
    LanczosWorkspace<T>& workspace, const LanczosOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/LanczosEigenSolver.inl"
