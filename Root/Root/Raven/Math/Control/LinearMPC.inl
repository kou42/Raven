#pragma once
namespace Raven::math::control
{
template <std::floating_point T, std::size_t N, std::size_t M>
LinearMPCResult<T, M> SolveLinearMPC(const LinearMPCProblem<T, N, M>& problem,
    const DenseVector<T, N>& initial, LinearMPCWorkspace<T, N, M>& workspace, std::size_t limit, T tolerance)
{
    LinearMPCResult<T, M> result{};
    const std::size_t horizon = problem.Horizon;
    if (horizon == 0 || horizon > 256 || limit == 0 || std::isfinite(tolerance) == false || tolerance <= 0 ||
        detail::IsFinite(initial) == false || detail::IsFinite(problem.A) == false || detail::IsFinite(problem.B) == false ||
        detail::IsFinite(problem.Lower) == false || detail::IsFinite(problem.Upper) == false || detail::IsFinite(problem.StateReference) == false || detail::IsFinite(problem.InputReference) == false ||
        detail::ValidateSymmetric(problem.Q, false) == false || detail::ValidateSymmetric(problem.R, true) == false || detail::ValidateSymmetric(problem.TerminalQ, false) == false)
    {
        return result;
    }
    for (std::size_t i = 0; i < M; ++i)
    {
        if (problem.Lower[i] > problem.Upper[i]) { return result; }
    }
    const auto project = [&](DenseVector<T, M> input) {
        for (std::size_t i = 0; i < M; ++i) { input[i] = std::clamp(input[i], problem.Lower[i], problem.Upper[i]); }
        return input;
    };
    const auto fallback = project(problem.InputReference);
    const auto q = detail::Symmetric(problem.Q);
    const auto r = detail::Symmetric(problem.R);
    const auto terminalQ = detail::Symmetric(problem.TerminalQ);
    result.FirstControl = fallback;
    const auto& previous = workspace.PreviousProblem;
    const bool canWarmStart = previous.has_value() && workspace.Controls.size() == horizon && previous->Horizon == horizon &&
        previous->A == problem.A && previous->B == problem.B && previous->Q == problem.Q && previous->R == problem.R &&
        previous->TerminalQ == problem.TerminalQ && previous->Lower == problem.Lower && previous->Upper == problem.Upper &&
        previous->StateReference == problem.StateReference && previous->InputReference == problem.InputReference;
    auto& controls = workspace.Trial;
    auto& candidate = workspace.Candidate;
    auto& states = workspace.TrialStates;
    auto& gradient = workspace.Gradient;
    try
    {
        controls.resize(horizon);
        candidate.resize(horizon);
        gradient.resize(horizon);
        states.resize(horizon + 1);
    }
    catch (const std::bad_alloc&)
    {
        result.Status = ControlStatus::NumericalFailure;
        return result;
    }
    for (std::size_t k = 0; k < horizon; ++k)
    {
        controls[k] = canWarmStart ? project(workspace.Controls[std::min(k + 1, horizon - 1)]) : fallback;
    }
    // 前回の受理解は計算中に上書きしません。
    const auto evaluate = [&](const auto& inputs, T& cost) {
        states[0] = initial;
        cost = 0;
        for (std::size_t k = 0; k < horizon; ++k)
        {
            const auto x = detail::Subtract(states[k], problem.StateReference);
            const auto u = detail::Subtract(inputs[k], problem.InputReference);
            cost += T(.5) * (DenseDot(x, DenseMultiply(q, x)) + DenseDot(u, DenseMultiply(r, u)));
            states[k + 1] = detail::Add(DenseMultiply(problem.A, states[k]), DenseMultiply(problem.B, inputs[k]));
            if (detail::IsFinite(states[k + 1]) == false) { return false; }
        }
        const auto error = detail::Subtract(states.back(), problem.StateReference);
        cost += T(.5) * DenseDot(error, DenseMultiply(terminalQ, error));
        return std::isfinite(cost);
    };
    if (evaluate(controls, result.Cost) == false)
    {
        result.Status = ControlStatus::NumericalFailure;
        return result;
    }
    for (std::size_t iteration = 0; iteration <= limit; ++iteration)
    {
        result.Iterations = iteration;
        auto adjoint = DenseMultiply(terminalQ, detail::Subtract(states.back(), problem.StateReference));
        result.ProjectedGradientNorm = 0;
        for (std::size_t k = horizon; k-- > 0;)
        {
            gradient[k] = detail::Add(DenseMultiply(r, detail::Subtract(controls[k], problem.InputReference)), DenseMultiply(DenseTranspose(problem.B), adjoint));
            adjoint = detail::Add(DenseMultiply(q, detail::Subtract(states[k], problem.StateReference)), DenseMultiply(DenseTranspose(problem.A), adjoint));
            if (detail::IsFinite(gradient[k]) == false || detail::IsFinite(adjoint) == false)
            {
                result.Status = ControlStatus::NumericalFailure;
                return result;
            }
            const auto difference = detail::Subtract(controls[k], project(detail::Subtract(controls[k], gradient[k])));
            for (T value : difference) { result.ProjectedGradientNorm = std::max(result.ProjectedGradientNorm, std::abs(value)); }
        }
        if (result.ProjectedGradientNorm <= tolerance || iteration == limit)
        {
            result.Status = result.ProjectedGradientNorm <= tolerance ? ControlStatus::Success : ControlStatus::IterationLimit;
            result.FirstControl = controls.front();
            result.IsFeasible = true;
            workspace.Controls.swap(controls);
            workspace.States.swap(workspace.TrialStates);
            workspace.PreviousProblem = problem;
            return result;
        }
        bool accepted = false;
        T alpha = 1;
        for (unsigned int attempt = 0; attempt < 32; ++attempt)
        {
            T change = 0;
            for (std::size_t k = 0; k < horizon; ++k)
            {
                candidate[k] = project(detail::Subtract(controls[k], detail::Scale(gradient[k], alpha)));
                change += DenseDot(gradient[k], detail::Subtract(candidate[k], controls[k]));
            }
            T cost = 0;
            if (evaluate(candidate, cost) && cost <= result.Cost + T(1e-4) * change)
            {
                controls.swap(candidate);
                result.Cost = cost;
                accepted = true;
                break;
            }
            alpha *= T(.5);
        }
        if (accepted == false)
        {
            result.Status = ControlStatus::LineSearchFailed;
            result.IsFeasible = true;
            result.FirstControl = controls.front();
            return result;
        }
    }
    return result;
}
}
