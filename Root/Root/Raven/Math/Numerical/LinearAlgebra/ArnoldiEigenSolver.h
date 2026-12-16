#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/KrylovEigenSupport.h"

#include <complex>
#include <cstdint>
#include <span>
#include <vector>

namespace Raven::math
{
// 求める固有値の並べ方です。一般の実行列の固有値は複素数になり得ます。
enum class ArnoldiTarget
{
    LargestMagnitude,
    LargestReal,
    SmallestReal
};

template<std::floating_point T>
struct ArnoldiOptions
{
    ArnoldiTarget m_Target = ArnoldiTarget::LargestMagnitude;
    // 基底の本数 m（Hessenberg 行列の次元）。0 は min(n, max(2k + 1, 20))。n を超える値は n に切り詰めます。
    // m < n では m ≥ k + 2 が必要です（共役対を分けないよう、保持する本数を 1 増やす余地を残すため）。
    std::size_t m_BasisSize = 0;
    // 相対残差 ‖A·x − θ·x‖ / scale の許容値（scale は KrylovEigenResult を参照）。
    T m_Tolerance = std::numeric_limits<T>::epsilon() * T(1024);
    std::size_t m_MaxRestarts = 1000;
    std::uint32_t m_Seed = 1;
};

namespace detail
{
template<std::floating_point T>
struct ArnoldiAccess;
}

// Arnoldi の作業領域です。基底 (m + 1)·n、Hessenberg 行列とその作業用・変換の累積に m² を 3 本、
// Ritz ベクトル（Hessenberg 座標）と逆反復の複素 LU に複素 m² を 2 本、Ritz 値・並べ替え・行交換用に m、
// 基底の変換用の一時領域（KrylovChunkRows·m）、真の残差の計算用に 4n（x の実部・虚部と、それぞれの A·x）を保持します。
// 同じか小さい寸法・基底数の再利用では割当が発生しません。1 つの workspace を複数の求解で同時に使うことは禁止です。
template<std::floating_point T>
class ArnoldiWorkspace
{
public:
    void Reserve(std::size_t size, std::size_t basisSize);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::ArnoldiAccess<T>;

    std::vector<T> m_Basis;                // V（(m + 1) 本、各 n 要素の連続配置）
    std::vector<T> m_Hessenberg;           // H = VᵀAV（m × m、行優先、上 Hessenberg）
    std::vector<T> m_Work;                 // 固有値計算・シフト適用に使う H の複製
    std::vector<T> m_Transform;            // シフトの直交変換の累積 Q（m × m）
    std::vector<T> m_RitzReal;             // θ の実部
    std::vector<T> m_RitzImag;             // θ の虚部
    std::vector<T> m_Coefficients;         // Gram-Schmidt の係数
    std::vector<std::size_t> m_Order;      // 目的の順に並べた Ritz 値の添字
    std::vector<unsigned char> m_IsUsed;   // シフト適用で共役対の片方を処理済みにする印
    std::vector<std::size_t> m_Pivots;     // 逆反復の LU の行交換
    std::vector<std::complex<T>> m_RitzVectors;  // H の固有ベクトル（m × m、列 i が order[i] の固有ベクトル）
    std::vector<std::complex<T>> m_Factor;       // 逆反復の (H − θI) の LU
    std::vector<T> m_Chunk;                // KrylovTransformBasis の一時領域
    std::vector<T> m_Real;                 // x の実部・虚部（各 n）
    std::vector<T> m_Product;              // A·Re(x)、A·Im(x)（各 n）
};

// 一般の（非対称の）実行列 A の固有値 k 個（k = eigenvalues.size()）と固有ベクトルを、目的の並びの先頭から求めます。
// 方式: 完全再直交化（修正 Gram-Schmidt 2 回）付き Arnoldi と implicit restart（Sorensen 1992、ARPACK の方式）。
// 不要な Ritz 値をシフトとして Hessenberg 行列に QR ステップを適用し（実シフトは単シフト、複素共役対は Francis の二重シフトで
// 実演算のまま）、Krylov 空間を目的の固有値の方向に絞ってから拡張し直します。Hessenberg 行列の固有値は Francis の二重シフト
// QR 法、その固有ベクトルは複素の逆反復で求めます。
// 並びは ArnoldiTarget の順で、値が等しい場合（共役対など）は虚部の大きい方（正）が先です。共役対が k 個目で分かれる場合は、
// 内部では対の両方を保持し（再始動を実演算のまま行うため）、出力には先頭 k 個だけを書きます。
// eigenvectors は n × k の複素数で、固有ベクトル i を [i·n, (i + 1)·n) に 2 ノルム 1 で格納します（位相は不定）。
// 制限: Lanczos と同じく、1 本の開始ベクトルの Krylov 空間では重複固有値は原則 1 回だけ現れます（LanczosEigenSolver.h）。
// 非正規性の強い A では、残差が小さくても固有値の誤差は大きくなり得ます（残差の判定は固有値の精度を保証しません）。
// 前処理・shift-invert・一般化固有値問題は対象外です。
// k = 0 は何もせず Converged、k > n・寸法不一致・許容値が正の有限値でない・m < n かつ m < k + 2 は InvalidInput です。
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] KrylovEigenResult<T> SolveArnoldiEigen(
    const TOperator& op, std::span<std::complex<T>> eigenvalues, std::span<std::complex<T>> eigenvectors,
    ArnoldiWorkspace<T>& workspace, const ArnoldiOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/ArnoldiEigenSolver.inl"
