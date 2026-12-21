#include "Raven/Math/Control/LinearMPC.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>

namespace
{
std::size_t g_Allocations = 0;
}

void* operator new(std::size_t size)
{
    ++g_Allocations;
    if (void* pMemory = std::malloc(size == 0 ? 1 : size))
    {
        return pMemory;
    }
    throw std::bad_alloc{};
}
void operator delete(void* pMemory) noexcept { std::free(pMemory); }
void operator delete(void* pMemory, std::size_t) noexcept { std::free(pMemory); }

int main()
{
    namespace Math = Raven::math;
    namespace Control = Raven::math::control;
    Control::LinearMPCProblem<double, 2, 1> problem{};
    problem.A = {{{1, .1}, {0, 1}}};
    problem.B = {{{.005}, {.1}}};
    problem.Q = {{{4, 0}, {0, 1}}};
    problem.R = {{{.5}}};
    problem.TerminalQ = {{{10, 0}, {0, 2}}};
    problem.Lower = {-1};
    problem.Upper = {1};
    for (std::size_t horizon : {10u, 20u, 40u})
    {
        problem.Horizon = horizon;
        Control::LinearMPCWorkspace<double, 2, 1> workspace{};
        const Math::DenseVector<double, 2> x{2, 0};
        for (int k = 0; k < 3; ++k)
        {
            if (Control::SolveLinearMPC(problem, x, workspace).IsFeasible == false) { return 1; }
        }
        std::array<double, 500> samples{};
        double maxResidual = 0;
        std::size_t maxIterations = 0;
        const auto before = g_Allocations;
        for (double& elapsed : samples)
        {
            const auto start = std::chrono::steady_clock::now();
            const auto result = Control::SolveLinearMPC(problem, x, workspace);
            elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (result.IsFeasible == false || result.Status != Control::ControlStatus::Success) { return 1; }
            maxResidual = std::max(maxResidual, result.ProjectedGradientNorm);
            maxIterations = std::max(maxIterations, result.Iterations);
        }
        const auto allocations = g_Allocations - before;
        const auto workspaceBytes = (workspace.Controls.capacity() + workspace.Trial.capacity() + workspace.Candidate.capacity() + workspace.Gradient.capacity()) * sizeof(Math::DenseVector<double, 1>) +
            (workspace.States.capacity() + workspace.TrialStates.capacity()) * sizeof(Math::DenseVector<double, 2>);
        std::sort(samples.begin(), samples.end());
        std::cout << "MPC H=" << horizon << " median_ms=" << samples[250] << " p95_ms=" << samples[474]
            << " max_ms=" << samples.back() << " iterations=" << maxIterations << " residual=" << maxResidual
            << " allocations=" << allocations << " workspace_bytes=" << workspaceBytes << '\n';
        if (allocations != 0) { return 1; }
    }
    return 0;
}
