#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"

#include <span>
#include <vector>

namespace Raven::math
{
// 長方形（m × n）の演算子 A の転置作用の契約です（Master Roadmap の選択指針「LSQR/LSMR（転置作用の契約が必要）」）。
// - GetSize() は行数 m、GetColumnCount() は列数 n です（既存 SparseMatrix と同じ意味）。
// - Apply(x, y) は y = A·x（x は n、y は m）、ApplyTranspose(y, x) は x = Aᵀ·y（y は m、x は n）を書き、失敗を false で返します。
// - ApplyTranspose は Apply の厳密な転置（すべての x, y で ⟨A·x, y⟩ = ⟨x, Aᵀ·y⟩）であることが前提で、解法は検査しません。
//   転置が一致しない演算子では、Golub–Kahan 二重対角化の前提が崩れ、収束も停止判定の意味も保証されません。
// - 同じ入力には同じ結果を返し、入出力は別領域です（MatrixFreeOperator と同じ）。
template<class TOperator, class T>
concept MatrixFreeTransposeOperator = std::floating_point<T> &&
    requires(const TOperator& op, std::span<const T> input, std::span<T> output)
{
    { op.GetSize() } -> std::same_as<std::size_t>;
    { op.GetColumnCount() } -> std::same_as<std::size_t>;
    { op.Apply(input, output) } -> std::same_as<bool>;
    { op.ApplyTranspose(input, output) } -> std::same_as<bool>;
};

// LSQR / LSMR の停止条件です。SOL（Stanford Systems Optimization Laboratory）の参照実装の atol・btol と同じ意味です。
// - 適合（A·x = b が解を持つ）: ‖r̄‖ ≤ m_RhsTolerance·‖b‖ + m_OperatorTolerance·‖Ā‖·‖x‖
// - 最小二乗: ‖Aᵀ·r − λ²·Δx‖ ≤ m_OperatorTolerance·‖Ā‖·‖r̄‖
// ここで r = b − A·x、Δx は初期値からの補正量、r̄ = [r; −λ·Δx]（減衰付きの拡大系の残差）、‖Ā‖ は解法が二重対角化から
// 推定する Frobenius ノルム（LSQR は ‖[A; λI]‖、LSMR は ‖A‖ の推定。いずれも下からの推定）です。b = 0 では ‖b‖ を 1 とします。
// 条件数の上限による停止（SOL の conlim）は実装していません。
template<std::floating_point T>
struct LeastSquaresOptions
{
    T m_OperatorTolerance = std::numeric_limits<T>::epsilon() * T(1024);
    T m_RhsTolerance = std::numeric_limits<T>::epsilon() * T(1024);
    // 減衰（Tikhonov 正則化）係数 λ ≥ 0。min ‖A·Δx − r₀‖² + λ²‖Δx‖² を解きます（r₀ = b − A·x₀）。
    // λ は初期値 x₀ からの補正量 Δx に掛かります（SciPy の lsqr / lsmr の x0 と同じ扱い）。
    // ‖x‖ 自体を正則化したい場合は x₀ = 0 から始めてください。
    T m_Damping = T{};
    std::size_t m_MaxIterations = 1000;
};

// 終了時に x から直接計算した値を報告します（漸化式の推定値ではありません）。
template<std::floating_point T>
struct LeastSquaresSolveResult
{
    MatrixFreeStatus m_Status = MatrixFreeStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    // ‖b − A·x‖ と、正規方程式の残差 ‖Aᵀ(b − A·x) − λ²·Δx‖。
    T m_ResidualNorm = std::numeric_limits<T>::infinity();
    T m_NormalResidualNorm = std::numeric_limits<T>::infinity();
    // 二重対角化から推定した ‖Ā‖_F と条件数（停止判定に使った値）。
    T m_OperatorNormEstimate = T{};
    T m_ConditionEstimate = T{};
    // 適合系の条件で収束した場合 true、最小二乗の条件で収束した場合 false です。
    bool m_IsCompatible = false;
};

namespace detail
{
template<std::floating_point T>
struct LeastSquaresAccess;
}

// LSQR の作業領域です。寸法 m のベクトル 2 本（u、A·v の一時領域）と寸法 n のベクトル 4 本（v、w、Δx、Aᵀ·u の一時領域）を
// 保持します。短い漸化式のため反復数に依存しない固定量です。同じか小さい寸法の再利用では割当が発生しません。
// 1 つの workspace を複数の求解で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class LsqrWorkspace
{
public:
    void Reserve(std::size_t rows, std::size_t columns);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::LeastSquaresAccess<T>;

    std::vector<T> m_Left;           // u（左特異ベクトル側の Golub–Kahan ベクトル、寸法 m）
    std::vector<T> m_RowTemporary;   // A·v と真残差 b − A·x（寸法 m）
    std::vector<T> m_Right;          // v（右側の Golub–Kahan ベクトル、寸法 n）
    std::vector<T> m_Direction;      // w（解の更新方向）
    std::vector<T> m_Correction;     // Δx（初期値からの補正量）
    std::vector<T> m_ColumnTemporary;  // Aᵀ·u、更新後の Δx の候補、真の正規方程式残差
};

// LSMR の作業領域です。寸法 m のベクトル 2 本と寸法 n のベクトル 5 本（v、h、h̄、Δx、一時領域）を保持します。
template<std::floating_point T>
class LsmrWorkspace
{
public:
    void Reserve(std::size_t rows, std::size_t columns);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::LeastSquaresAccess<T>;

    std::vector<T> m_Left;
    std::vector<T> m_RowTemporary;
    std::vector<T> m_Right;
    std::vector<T> m_Direction;      // h
    std::vector<T> m_DirectionBar;   // h̄
    std::vector<T> m_Correction;
    std::vector<T> m_ColumnTemporary;
};

// LSQR（Paige & Saunders 1982）で min ‖A·x − b‖（λ > 0 では min ‖A·Δx − r₀‖² + λ²‖Δx‖²）を解きます。
// A は m × n の任意の形（m < n・m > n・ランク落ちを許す）です。x₀ = 0 から始めると、ランク落ちでも最小ノルム解に向かいます。
// solution（寸法 n）の初期値 x₀ から開始し、x₀ + Δx を格納します。rhs（寸法 m）と solution は別領域です。
// 1 反復は Golub–Kahan 二重対角化 1 ステップ（A と Aᵀ の適用 各 1 回）です。
// 漸化式の推定値が停止条件を満たしたら x から真の値を計算し（A・Aᵀ 各 1 回）、満たせば Converged、満たさなければ反復を続けます。
// 再始動はしません（λ > 0 では x からの再始動が元の問題と一致しないため）。
// 結果: Converged / IterationLimit / InvalidInput（寸法・非有限・領域の重なり・許容値・λ）/ OperatorFailure / Breakdown（漸化式の非有限）。
// 失敗時も solution には最後の有限な反復値（x₀ + Δx）を格納します（OperatorFailure では残差を +Inf と報告します）。
// x₀ = 0 でも b ≠ 0 なら初回に A を 1 回適用します（r₀ = b − A·x₀ を一般の x₀ と同じ経路で計算するため）。
template<std::floating_point T, MatrixFreeTransposeOperator<T> TOperator>
[[nodiscard]] LeastSquaresSolveResult<T> SolveMatrixFreeLSQR(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    LsqrWorkspace<T>& workspace, const LeastSquaresOptions<T>& options = {});

// LSMR（Fong & Saunders 2011）です。LSQR と同じ問題・契約・停止条件で、正規方程式の残差 ‖Aᵀ·r̄‖ を Krylov 空間上で
// 最小化します（‖Aᵀ·r̄‖ が単調減少するため、最小二乗の条件で早めに止めやすい）。1 反復は A と Aᵀ の適用 各 1 回です。
template<std::floating_point T, MatrixFreeTransposeOperator<T> TOperator>
[[nodiscard]] LeastSquaresSolveResult<T> SolveMatrixFreeLSMR(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    LsmrWorkspace<T>& workspace, const LeastSquaresOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/KrylovLeastSquares.inl"
