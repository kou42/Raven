#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"

#include <span>
#include <vector>

namespace Raven::math
{
// GMRES(m) の設定です。m_Base は既存 CG/PCG と同じ停止基準（終了時の相対真残差、b = 0 は絶対残差）と、
// Arnoldi 1 ステップを 1 反復とする最大反復数です。m_Restart は 1 cycle の Krylov 次元 m で、0 は InvalidInput です。
template<std::floating_point T>
struct GmresOptions
{
    IterativeSolveOptions<T> m_Base{};
    std::size_t m_Restart = 30;
};

namespace detail
{
template<std::floating_point T>
struct GmresAccess;
}

// GMRES の作業領域です。呼出側で保持して再利用すると、同じ寸法の 2 回目以降の求解で割当が発生しません。
// 1 つの workspace を複数の求解で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class GmresWorkspace
{
public:
    // 寸法 size と Krylov 次元 restart に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size, std::size_t restart);
    [[nodiscard]] std::size_t GetStorageBytes() const;

    // 直近の cycle で生成した Arnoldi 基底の本数（解の更新に使った次元 + 1、happy breakdown 時は次元と同じ）です。
    // 検証（直交性の測定）用で、次の求解または Reserve で上書きされます。
    [[nodiscard]] std::size_t GetLastBasisCount() const;
    [[nodiscard]] std::span<const T> GetBasisVector(std::size_t index) const;

private:
    friend struct detail::GmresAccess<T>;

    std::size_t m_Size = 0;
    std::size_t m_Restart = 0;
    std::size_t m_LastBasisCount = 0;
    std::vector<T> m_Basis;        // (m + 1) × n。列 j が基底 v_j です。
    std::vector<T> m_Hessenberg;   // (m + 1) × m の列優先。Givens 回転後は上三角になります。
    std::vector<T> m_Cosines;      // m
    std::vector<T> m_Sines;        // m
    std::vector<T> m_Rhs;          // m + 1。回転後の最小二乗右辺 g です。
    std::vector<T> m_Coefficients; // m。後退代入の解 y です。
    std::vector<T> m_Residual;     // n。真残差と、基底の線形結合 V·y の一時領域を兼ねます。
    std::vector<T> m_Conditioned;  // n。M⁻¹ を掛けたベクトルです。
};

// 右前処理なしの restart 付き GMRES(m) で A·x = b を解きます。A の対称性は要求しません。
// solution の初期値から開始し、最後の有限な反復値を格納します。rhs と solution は別領域です。
// m_RelativeResidual は終了時に b - A·x を直接計算した値です。
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreeGMRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    GmresWorkspace<T>& workspace, const GmresOptions<T>& options = {});

// 右前処理付き GMRES(m) です。A·M⁻¹·u = b を解き x = x₀ + M⁻¹·V·y とするため、
// Krylov 内の残差推定と終了時の真残差は同じ前処理なしの量 b - A·x を指します。
// preconditioner(r, z) は z に M⁻¹·r を書き、失敗を false で返します。M⁻¹ は反復中に変わらない線形写像が前提です（flexible GMRES は対象外）。
template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreePreconditionedGMRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    GmresWorkspace<T>& workspace, const GmresOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.inl"
