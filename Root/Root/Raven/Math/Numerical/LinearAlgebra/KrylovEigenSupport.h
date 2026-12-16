#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"

#include <cstdint>
#include <span>

namespace Raven::math
{
// Lanczos / Arnoldi（疎固有値）に共通の結果です。
// m_Status:
// - Converged: 返したすべての固有対で、終了時に A を直接適用して測った ‖A·y − θ·y‖ ≤ tolerance·scale（y は 2 ノルム 1）。
// - IterationLimit: 再始動回数の上限に達した（返した値は最後の Ritz 対）。
// - Breakdown: Krylov 空間が全空間に達した（それ以上改善できない）のに許容値に届かない、または射影行列の固有値計算の失敗・非有限。
// - InvalidInput / OperatorFailure: 入力の不正 / 演算子の失敗（false または非有限の出力）。
// scale は反復中に得た ‖A·v‖（v は基底ベクトル）と |Ritz 値| の最大で、‖A‖₂ の下からの推定です。
template<std::floating_point T>
struct KrylovEigenResult
{
    MatrixFreeStatus m_Status = MatrixFreeStatus::InvalidInput;
    // 再始動の回数と、演算子の適用回数（終了時の真の残差の計算を含む）。
    std::size_t m_Restarts = 0;
    std::size_t m_OperatorApplications = 0;
    // 返した固有対の、真の相対残差の最大値と、その分母に使った scale。
    T m_MaxRelativeResidual = std::numeric_limits<T>::infinity();
    T m_NormEstimate = T{};
};

namespace detail
{
// 基底の変換（KrylovTransformBasis）で一度に計算する行数です。一時領域は KrylovChunkRows·m で、n に依存しません。
inline constexpr std::size_t KrylovChunkRows = 256;

// 開始ベクトルを seed から決定的に作ります（[−0.5, 0.5) の一様乱数）。
// std::uniform_real_distribution は標準ライブラリの実装ごとに結果が異なるため、規格で出力が決まる mt19937 から直接作り、
// コンパイラによらず同じ開始ベクトル（したがって同じ反復）にします。
template<std::floating_point T>
void KrylovStartVector(std::span<T> output, std::uint32_t seed);

// basis の先頭 count 本（各 n 要素、連続配置で正規直交）に対して vector を修正 Gram-Schmidt で 2 回直交化します。
// 1 回目と 2 回目の射影係数の和を coefficients[0..count) に書き、直交化後の 2 ノルムを返します。
// 2 回目は、1 回目で生じる丸め誤差（‖w‖ が大きく減った場合に顕著）による直交性の喪失を抑えるためです
// （GMRES の「条件付き 1 回」と異なり、固有値では Ritz ベクトルの精度に直結するため常に 2 回行います）。
template<std::floating_point T>
T KrylovOrthogonalize(std::span<const T> basis, std::size_t count, std::span<T> vector, std::span<T> coefficients);

// basis の先頭 rows 本を、行優先 rows × columns 行列 transform（先頭次元 stride）で右から掛けた columns 本に置き換えます
// （V[:, 0..columns) ← V[:, 0..rows)·Q）。columns ≤ rows が前提です。
// 基底を丸ごと複製しないよう、成分を chunk.size() / columns 行ずつ一時領域に計算して書き戻します。
template<std::floating_point T>
void KrylovTransformBasis(std::span<T> basis, std::size_t size, std::size_t rows, std::span<const T> transform,
    std::size_t stride, std::size_t columns, std::span<T> chunk);
}
}

#include "Raven/Math/Numerical/LinearAlgebra/KrylovEigenSupport.inl"
