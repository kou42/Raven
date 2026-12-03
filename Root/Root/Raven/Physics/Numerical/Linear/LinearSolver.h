#pragma once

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

enum class LinearMethod { Jacobi, ConjugateGradient, JacobiPreconditionedCG };
enum class LinearStatus { Converged, IterationLimit, InvalidInput, RequiresPositiveDefinite, Breakdown };

struct LinearSolveOptions
{
    std::size_t m_MaxIterations = 1000;
    double m_RelativeTolerance = 1e-8;
    double m_AbsoluteTolerance = 0.0;
};

struct LinearSolveResult
{
    LinearStatus m_Status = LinearStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    double m_ResidualNorm = 0.0;
};

class LinearWorkspace
{
    friend LinearSolveResult Solve(const LinearOperator&, LinearMethod, std::span<const double>,
        std::span<double>, const LinearSolveOptions&, LinearWorkspace&);
    std::array<std::vector<double>, 5> m_Buffers;
};

// スケーリングした L2 ノルム。巨大値の二乗で中間結果をあふれさせない。
double LinearNorm(std::span<const double> values);

// solution は初期値を入力し、反復を完了した最新値を返す。rhs と同じ領域を使用できない。
// 停止判定は ||rhs - A*x||₂ <= max(absTol, relTol * ||rhs||₂)。作業領域は同時に共有しない。
LinearSolveResult Solve(const LinearOperator& op, LinearMethod method, std::span<const double> rhs,
    std::span<double> solution, const LinearSolveOptions& options, LinearWorkspace& workspace);

} // namespace Raven::ph::numerical
