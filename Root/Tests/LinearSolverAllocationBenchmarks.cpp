#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <vector>

namespace
{
struct AllocationStats
{
    std::size_t m_Calls = 0;
    std::size_t m_Bytes = 0;
    std::size_t m_Peak = 0;
};

struct AllocationTracker
{
    std::size_t m_Live = 0;
    AllocationStats* m_pStats = nullptr;
};

#ifdef RAVEN_CSV04_TRACK_ALLOCATIONS
constexpr bool IsInstrumented = true;
thread_local AllocationTracker* g_pTracker = nullptr;

struct alignas(std::max_align_t) AllocationHeader
{
    std::size_t m_Size;
    AllocationTracker* m_pOwner;
};

void* Allocate(std::size_t size)
{
    const std::size_t payload = std::max(size, std::size_t{1});
    if (payload > std::numeric_limits<std::size_t>::max() - sizeof(AllocationHeader))
    {
        throw std::bad_alloc{};
    }
    while (true)
    {
        void* pBlock = std::malloc(sizeof(AllocationHeader) + payload);
        if (pBlock != nullptr)
        {
            ::new (pBlock) AllocationHeader{size, g_pTracker};
            if (g_pTracker != nullptr)
            {
                AllocationStats& stats = *g_pTracker->m_pStats;
                ++stats.m_Calls;
                stats.m_Bytes += size;
                g_pTracker->m_Live += size;
                stats.m_Peak = std::max(stats.m_Peak, g_pTracker->m_Live);
            }
            // malloc の基点から max_align_t 境界のヘッダー1個分を進めた領域を返します。
            return static_cast<std::byte*>(pBlock) + sizeof(AllocationHeader);
        }
        const std::new_handler handler = std::get_new_handler();
        if (handler == nullptr)
        {
            throw std::bad_alloc{};
        }
        handler();
    }
}

void Free(void* pMemory) noexcept
{
    if (pMemory != nullptr)
    {
        auto* pHeader = reinterpret_cast<AllocationHeader*>(
            static_cast<std::byte*>(pMemory) - sizeof(AllocationHeader));
        if (pHeader->m_pOwner != nullptr)
        {
            // 窓の外で解放される workspace も、元のトラッカーの生存量から差し引きます。
            pHeader->m_pOwner->m_Live -= pHeader->m_Size;
        }
        std::free(pHeader);
    }
}
#else
constexpr bool IsInstrumented = false;
#endif
} // namespace

#ifdef RAVEN_CSV04_TRACK_ALLOCATIONS
// 計数版のテスト実行ファイルだけで通常アラインメントの new/delete を置き換えます。
void* operator new(std::size_t size) { return Allocate(size); }
void* operator new[](std::size_t size) { return Allocate(size); }
void operator delete(void* pMemory) noexcept { Free(pMemory); }
void operator delete[](void* pMemory) noexcept { Free(pMemory); }
void operator delete(void* pMemory, std::size_t) noexcept { Free(pMemory); }
void operator delete[](void* pMemory, std::size_t) noexcept { Free(pMemory); }
#endif

namespace
{
namespace math = Raven::math;
namespace physics = Raven::ph::numerical;
using Clock = std::chrono::steady_clock;

constexpr double Tolerance = 1e-8;
constexpr std::size_t MaxIterations = 128;
constexpr std::size_t SmallSize = 512;
constexpr std::size_t LargeSize = 4096;
constexpr std::size_t TimingSamples = 11;

enum class Solver { MathCG, PhysicsCG, MathPCG, PhysicsPCG };
constexpr std::array Solvers{Solver::MathCG, Solver::PhysicsCG, Solver::MathPCG, Solver::PhysicsPCG};
constexpr std::array SolverNames{"Math CG", "Physics CG", "Math PCG", "Physics PCG"};

struct Stage
{
    const char* m_pName;
    std::size_t m_Size;
};

constexpr std::array Stages{Stage{"cold", SmallSize}, Stage{"warm", SmallSize}, Stage{"grow", LargeSize},
    Stage{"shrink", SmallSize}, Stage{"regrow", LargeSize}};

struct Stencil
{
    std::span<const double> m_Diagonal;

    std::size_t GetSize() const { return m_Diagonal.size(); }
    bool IsSymmetricPositiveDefinite() const { return true; }

    bool GetDiagonal(std::span<double> output) const
    {
        std::ranges::copy(m_Diagonal, output.begin());
        return true;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            double value = m_Diagonal[i] * input[i];
            if (i > 0)
            {
                value -= input[i - 1];
            }
            if (i + 1 < input.size())
            {
                value -= input[i + 1];
            }
            output[i] = value;
        }
        return true;
    }
};

struct Fixture
{
    std::vector<double> m_Diagonal;
    std::vector<double> m_Rhs;

    explicit Fixture(std::size_t size) : m_Diagonal(size), m_Rhs(size)
    {
        std::vector<double> exact(size);
        for (std::size_t i = 0; i < size; ++i)
        {
            m_Diagonal[i] = i % 2 == 0 ? 3.0 : 4.0;
            const double magnitude = static_cast<double>(i % 7 + 1);
            exact[i] = i % 2 == 0 ? magnitude : -magnitude;
        }
        Stencil{m_Diagonal}.Apply(exact, m_Rhs);
    }
};

#ifdef RAVEN_CSV04_TRACK_ALLOCATIONS
class AllocationWindow
{
public:
    AllocationWindow(AllocationTracker& tracker, AllocationStats& stats) : m_Tracker(tracker)
    {
        stats.m_Peak = tracker.m_Live;
        tracker.m_pStats = &stats;
        g_pTracker = &tracker;
    }

    ~AllocationWindow()
    {
        g_pTracker = nullptr;
        m_Tracker.m_pStats = nullptr;
    }

    AllocationWindow(const AllocationWindow&) = delete;
    AllocationWindow& operator=(const AllocationWindow&) = delete;

private:
    AllocationTracker& m_Tracker;
};
#endif

struct Phase
{
    AllocationStats m_Allocation;
    double m_Milliseconds = 0.0;
};

template<typename TAction>
Phase Measure(AllocationTracker& tracker, TAction action)
{
    Phase phase;
#ifdef RAVEN_CSV04_TRACK_ALLOCATIONS
    const AllocationWindow window(tracker, phase.m_Allocation);
    action();
#else
    static_cast<void>(tracker);
    const auto start = Clock::now();
    action();
    phase.m_Milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
#endif
    return phase;
}

struct Sample
{
    Phase m_Setup;
    Phase m_Solve;
    std::size_t m_Retained = 0;
    std::size_t m_Iterations = 0;
    double m_RelativeResidual = 0.0;
    double m_TotalMilliseconds = 0.0;
    bool m_IsValid = false;
};

void Solve(Solver solver, const Stencil& op, std::span<const double> rhs, std::span<double> solution,
    const std::optional<math::MatrixFreeJacobi<double>>& jacobi, physics::LinearWorkspace& workspace, Sample& sample)
{
    constexpr math::IterativeSolveOptions<double> mathOptions{Tolerance, MaxIterations};
    constexpr physics::LinearSolveOptions physicsOptions{MaxIterations, Tolerance, 0.0};
    if (solver == Solver::MathCG || solver == Solver::MathPCG)
    {
        const auto result = solver == Solver::MathCG ?
            math::SolveMatrixFreeCG<double>(op, rhs, solution, mathOptions) :
            math::SolveMatrixFreePCG<double>(op, rhs, solution, *jacobi, mathOptions);
        sample.m_IsValid = result.m_Status == math::MatrixFreeStatus::Converged;
        sample.m_Iterations = result.m_Iterations;
        return;
    }
    using Method = physics::LinearMethod;
    const auto result = solver == Solver::PhysicsCG ?
        physics::SolveStatic<Method::ConjugateGradient>(op, rhs, solution, physicsOptions, workspace) :
        physics::SolveStatic<Method::JacobiPreconditionedCG>(op, rhs, solution, physicsOptions, workspace);
    sample.m_IsValid = result.m_Status == physics::LinearStatus::Converged;
    sample.m_Iterations = result.m_Iterations;
}

Sample RunStage(Solver solver, const Fixture& fixture, physics::LinearWorkspace& workspace,
    AllocationTracker& tracker, std::span<double> solution, std::span<double> applied)
{
    std::ranges::fill(solution, 0.0);
    const Stencil op{fixture.m_Diagonal};
    Sample sample;
    std::optional<math::MatrixFreeJacobi<double>> jacobi;
    Clock::time_point start;
    if constexpr (IsInstrumented == false)
    {
        start = Clock::now();
    }
    sample.m_Setup = Measure(tracker, [&]
    {
        if (solver == Solver::MathPCG)
        {
            // 共通対角は先に用意し、ここでは Math の逆対角の確保と構築だけを測ります。
            jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(fixture.m_Diagonal);
        }
    });
    if (solver == Solver::MathPCG && jacobi.has_value() == false)
    {
        return sample;
    }
    sample.m_Solve = Measure(tracker, [&]
    {
        Solve(solver, op, fixture.m_Rhs, solution, jacobi, workspace, sample);
    });
    jacobi.reset();
    if constexpr (IsInstrumented == false)
    {
        sample.m_TotalMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    sample.m_Retained = tracker.m_Live;

    op.Apply(solution, applied);
    double residual = 0.0;
    double rhsNorm = 0.0;
    for (std::size_t i = 0; i < applied.size(); ++i)
    {
        const double rhs = fixture.m_Rhs[i];
        rhsNorm = std::hypot(rhsNorm, rhs);
        residual = std::hypot(residual, rhs - applied[i]);
    }
    sample.m_RelativeResidual = residual / rhsNorm;
    sample.m_IsValid &= std::isfinite(sample.m_RelativeResidual) && sample.m_RelativeResidual <= 1.01 * Tolerance;
    return sample;
}

using Sequence = std::array<Sample, Stages.size()>;

bool RunSequence(Solver solver, const Fixture& small, const Fixture& large, Sequence& result)
{
    // 生成順を固定し、追跡ポインタを持つ workspace は tracker が生存している間に破棄します。
    AllocationTracker tracker;
    {
        physics::LinearWorkspace workspace;
        std::vector<double> solution(LargeSize);
        std::vector<double> applied(LargeSize);
        for (std::size_t i = 0; i < Stages.size(); ++i)
        {
            const std::size_t size = Stages[i].m_Size;
            const Fixture& fixture = size == SmallSize ? small : large;
            result[i] = RunStage(solver, fixture, workspace, tracker, std::span(solution).first(size),
                std::span(applied).first(size));
            if (result[i].m_IsValid == false)
            {
                return false;
            }
        }
    }
    return tracker.m_Live == 0;
}

bool CheckIsolation(const Fixture& small, const Fixture& large)
{
    // fixture を読み取り共有し、解・計測状態・workspace の所有者はジョブごとに独立させます。
    auto worker = [&](Solver solver)
    {
        Sequence result;
        return RunSequence(solver, small, large, result);
    };
    auto first = std::async(std::launch::async, worker, Solver::PhysicsPCG);
    auto second = std::async(std::launch::async, worker, Solver::PhysicsPCG);
    const bool firstPassed = first.get();
    const bool secondPassed = second.get();
    return firstPassed && secondPassed;
}

bool CheckAllocator()
{
#ifdef RAVEN_CSV04_TRACK_ALLOCATIONS
    AllocationTracker tracker;
    void* pMemory = nullptr;
    const Phase first = Measure(tracker, [&] { pMemory = ::operator new(64); });
    const auto retained = tracker.m_Live;
    const Phase second = Measure(tracker, [&]
    {
        void* pArray = ::operator new[](32);
        ::operator delete(pMemory);
        ::operator delete[](pArray);
    });
    return first.m_Allocation.m_Calls == 1 && first.m_Allocation.m_Bytes == 64 &&
        first.m_Allocation.m_Peak == 64 && retained == 64 && second.m_Allocation.m_Calls == 1 &&
        second.m_Allocation.m_Bytes == 32 && second.m_Allocation.m_Peak == 96 && tracker.m_Live == 0;
#else
    return true;
#endif
}

bool Report(const Fixture& small, const Fixture& large)
{
#ifdef RAVEN_CSV04_TRACK_ALLOCATIONS
    std::puts("solver | stage | n | iterations | setup calls | setup bytes | solve calls | solve bytes | peak live | retained");
    for (std::size_t index = 0; index < Solvers.size(); ++index)
    {
        Sequence result;
        if (RunSequence(Solvers[index], small, large, result) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < Stages.size(); ++i)
        {
            const auto& sample = result[i];
            const auto& setup = sample.m_Setup.m_Allocation;
            const auto& solve = sample.m_Solve.m_Allocation;
            std::printf("%s | %s | %zu | %zu | %zu | %zu | %zu | %zu | %zu | %zu\n", SolverNames[index],
                Stages[i].m_pName, Stages[i].m_Size, sample.m_Iterations, setup.m_Calls, setup.m_Bytes,
                solve.m_Calls, solve.m_Bytes, std::max(setup.m_Peak, solve.m_Peak), sample.m_Retained);
        }
    }
#else
    // 各計測で workspace を作り直し、cold→warm→grow→shrink→regrow の履歴を揃えます。
    std::array<std::array<Sequence, TimingSamples>, Solvers.size()> samples{};
    Sequence warmup;
    for (const Solver solver : Solvers)
    {
        if (RunSequence(solver, small, large, warmup) == false)
        {
            return false;
        }
    }
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        for (std::size_t slot = 0; slot < Solvers.size(); ++slot)
        {
            const std::size_t index = (sample + slot) % Solvers.size();
            if (RunSequence(Solvers[index], small, large, samples[index][sample]) == false)
            {
                return false;
            }
        }
    }
    std::puts("solver | stage | n | iterations | setup us | solve us | total us | min total us | max total us");
    for (std::size_t index = 0; index < Solvers.size(); ++index)
    {
        for (std::size_t stage = 0; stage < Stages.size(); ++stage)
        {
            std::array<double, TimingSamples> setup{};
            std::array<double, TimingSamples> solve{};
            std::array<double, TimingSamples> total{};
            const auto iterations = samples[index][0][stage].m_Iterations;
            for (std::size_t i = 0; i < TimingSamples; ++i)
            {
                const auto& result = samples[index][i][stage];
                if (result.m_Iterations != iterations)
                {
                    return false;
                }
                setup[i] = result.m_Setup.m_Milliseconds * 1000.0;
                solve[i] = result.m_Solve.m_Milliseconds * 1000.0;
                total[i] = result.m_TotalMilliseconds * 1000.0;
            }
            std::ranges::sort(setup);
            std::ranges::sort(solve);
            std::ranges::sort(total);
            std::printf("%s | %s | %zu | %zu | %.3f | %.3f | %.3f | %.3f | %.3f\n", SolverNames[index],
                Stages[stage].m_pName, Stages[stage].m_Size, iterations, setup[TimingSamples / 2],
                solve[TimingSamples / 2], total[TimingSamples / 2], total.front(), total.back());
        }
    }
#endif
    return true;
}
} // namespace

int main()
{
    const Fixture small(SmallSize);
    const Fixture large(LargeSize);
    if (CheckAllocator() == false || CheckIsolation(small, large) == false || Report(small, large) == false)
    {
        std::fputs("CSV04 allocation, isolation or solve validation failed.\n", stderr);
        return 1;
    }
    std::puts("CSV04 passed (independent workspaces and verified true residuals).");
    return 0;
}
