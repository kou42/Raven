#pragma once

#include "Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.h"
#include "Raven/Physics/Numerical/Linear/LinearOperatorConcept.h"
#include "Raven/Physics/Numerical/Linear/LinearSolveTypes.h"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace Raven::ph::numerical
{

class LinearOperator
{
public:
    virtual ~LinearOperator() = default;
    virtual std::size_t GetSize() const = 0;
    // input と output は別々の領域。実装の失敗は false で通知する。
    virtual bool Apply(std::span<const double> input, std::span<double> output) const = 0;
    virtual bool GetDiagonal(std::span<double> output) const = 0;
    // 対称正定値であることを演算子の構築側が保証できる場合だけ true。
    virtual bool IsSymmetricPositiveDefinite() const = 0;
};

class LinearWorkspace
{
    // 求解ごとに借用し、呼び出しをまたいで容量を再利用する。同時共有は不可。
    template <LinearMethod Method, LinearOperatorLike TOperator>
    friend LinearSolveResult SolveStatic(const TOperator&, std::span<const double>, std::span<double>,
        const LinearSolveOptions&, LinearWorkspace&, const CpuExecution&);

    std::array<std::vector<double>, 5> m_Buffers;
    DotWorkspace m_Dot;
};

// スケーリングした L2 ノルム。巨大値の二乗で中間結果をあふれさせない。
double LinearNorm(std::span<const double> values);

// solution は初期値を入力し、反復を完了した最新値を返す。rhs と同じ領域を使用できない。
// 停止判定は ||rhs - A*x||₂ <= max(absTol, relTol * ||rhs||₂)。作業領域は同時に共有しない。
LinearSolveResult Solve(const LinearOperator& op, LinearMethod method, std::span<const double> rhs,
    std::span<double> solution, const LinearSolveOptions& options, LinearWorkspace& workspace);

// 具体型から解法をコンパイル時に選ぶ。同じ停止判定と Workspace を使う。
template <LinearMethod Method, LinearOperatorLike TOperator>
LinearSolveResult SolveStatic(const TOperator& op, std::span<const double> rhs, std::span<double> solution,
    const LinearSolveOptions& options, LinearWorkspace& workspace);

// 実行方式は CG / PCG の曲率の内積に適用する。停止条件と実残差の計算は共通。
template <LinearMethod Method, LinearOperatorLike TOperator>
LinearSolveResult SolveStatic(const TOperator& op, std::span<const double> rhs, std::span<double> solution,
    const LinearSolveOptions& options, LinearWorkspace& workspace, const CpuExecution& execution);

} // namespace Raven::ph::numerical

#include "Raven/Physics/Numerical/Linear/LinearSolver.inl"
