#pragma once
namespace Raven::math::control
{
template <TrajectoryMethod Method, typename Model, std::floating_point T, std::size_t N, std::size_t M>
TrajectoryOptimizationResult<T> OptimizeTrajectory(const Model& model, const DenseVector<T, N>& initial,
    TrajectoryOptimizationWorkspace<T, N, M>& workspace, std::size_t maximumIterations, T tolerance)
{
    TrajectoryOptimizationResult<T> result{};
    const auto horizon = workspace.Controls.size();
    if (horizon == 0 || horizon > 256 || maximumIterations == 0 || std::isfinite(tolerance) == false || tolerance <= 0 || detail::IsFinite(initial) == false)
    {
        return result;
    }
    try
    {
        workspace.TrialStates.resize(horizon + 1);
        workspace.TrialControls.resize(horizon);
        workspace.Derivatives.resize(horizon);
        workspace.Feedforward.resize(horizon);
        workspace.Feedback.resize(horizon);
    }
    catch (const std::bad_alloc&)
    {
        result.Status = ControlStatus::NumericalFailure;
        return result;
    }
    const auto rollout = [&](const auto& controls, auto& states, T& cost) {
        ++result.RolloutEvaluations;
        states[0] = initial;
        cost = 0;
        for (std::size_t k = 0; k < horizon; ++k)
        {
            T stage = 0;
            if (detail::IsFinite(controls[k]) == false || model.StageCost(states[k], controls[k], stage) == false ||
                model.Step(states[k], controls[k], states[k + 1]) == false || detail::IsFinite(states[k + 1]) == false)
            {
                return false;
            }
            cost += stage;
        }
        T terminal = 0;
        if (model.TerminalCost(states.back(), terminal) == false)
        {
            return false;
        }
        cost += terminal;
        return std::isfinite(cost);
    };
    if (rollout(workspace.Controls, workspace.TrialStates, result.Cost) == false)
    {
        result.Status = ControlStatus::EvaluationFailure;
        return result;
    }
    try
    {
        // 受理側も先に確保し、確定後の追加確保を避けます。
        workspace.States.resize(horizon + 1);
    }
    catch (const std::bad_alloc&)
    {
        result.Status = ControlStatus::NumericalFailure;
        return result;
    }
    workspace.States.swap(workspace.TrialStates);
    T regularization = T(1e-6);
    for (std::size_t iteration = 0; iteration <= maximumIterations; ++iteration)
    {
        result.Iterations = iteration;
        result.Regularization = regularization;
        DenseVector<T, N> terminalGradient{};
        DenseMatrix<T, N> terminalHessian{};
        if (model.TerminalDerivatives(workspace.States.back(), terminalGradient, terminalHessian) == false || detail::IsFinite(terminalGradient) == false || detail::IsFinite(terminalHessian) == false)
        {
            result.Status = ControlStatus::EvaluationFailure;
            return result;
        }
        auto adjoint = terminalGradient;
        result.GradientNorm = 0;
        for (std::size_t k = horizon; k-- > 0;)
        {
            auto& d = workspace.Derivatives[k];
            d = {};
            ++result.DerivativeEvaluations;
            if (model.Derivatives(workspace.States[k], workspace.Controls[k], d) == false)
            {
                result.Status = ControlStatus::EvaluationFailure;
                return result;
            }
            if (detail::IsFinite(d.Fx) == false || detail::IsFinite(d.Fu) == false || detail::IsFinite(d.Lx) == false ||
                detail::IsFinite(d.Lu) == false || detail::IsFinite(d.Lxx) == false || detail::IsFinite(d.Luu) == false || detail::IsFinite(d.Lux) == false)
            {
                result.Status = ControlStatus::NumericalFailure;
                return result;
            }
            if constexpr (Method == TrajectoryMethod::DDP)
            {
                for (std::size_t i = 0; i < N; ++i)
                {
                    if (detail::IsFinite(d.Fxx[i]) == false || detail::IsFinite(d.Fuu[i]) == false || detail::IsFinite(d.Fux[i]) == false)
                    {
                        result.Status = ControlStatus::NumericalFailure;
                        return result;
                    }
                }
            }
            const auto gradient = detail::Add(d.Lu, DenseMultiply(DenseTranspose(d.Fu), adjoint));
            adjoint = detail::Add(d.Lx, DenseMultiply(DenseTranspose(d.Fx), adjoint));
            if (detail::IsFinite(gradient) == false || detail::IsFinite(adjoint) == false)
            {
                result.Status = ControlStatus::NumericalFailure;
                return result;
            }
            for (T value : gradient) { result.GradientNorm = std::max(result.GradientNorm, std::abs(value)); }
        }
        if (result.GradientNorm <= tolerance)
        {
            result.Status = ControlStatus::Success;
            return result;
        }
        if (iteration == maximumIterations)
        {
            break;
        }
        auto vx = terminalGradient;
        auto vxx = terminalHessian;
        T linearChange = 0;
        T quadraticChange = 0;
        bool valid = true;
        for (std::size_t k = horizon; k-- > 0;)
        {
            const auto& d = workspace.Derivatives[k];
            const auto qx = detail::Add(d.Lx, DenseMultiply(DenseTranspose(d.Fx), vx));
            const auto qu = detail::Add(d.Lu, DenseMultiply(DenseTranspose(d.Fu), vx));
            auto qxx = detail::Add(d.Lxx, DenseMultiply(DenseMultiply(DenseTranspose(d.Fx), vxx), d.Fx));
            auto quu = detail::Add(d.Luu, DenseMultiply(DenseMultiply(DenseTranspose(d.Fu), vxx), d.Fu));
            auto qux = detail::Add(d.Lux, DenseMultiply(DenseMultiply(DenseTranspose(d.Fu), vxx), d.Fx));
            if constexpr (Method == TrajectoryMethod::DDP)
            {
                for (std::size_t i = 0; i < N; ++i)
                {
                    qxx = detail::Add(qxx, detail::Scale(d.Fxx[i], vx[i]));
                    quu = detail::Add(quu, detail::Scale(d.Fuu[i], vx[i]));
                    qux = detail::Add(qux, detail::Scale(d.Fux[i], vx[i]));
                }
            }
            const auto regularized = detail::Add(detail::Symmetric(quu), detail::Scale(DenseIdentity<T, M>(), regularization));
            const auto factor = Cholesky(regularized);
            const auto feedback = detail::SolveSPD(regularized, detail::Scale(qux, T(-1)));
            if (factor.has_value() == false || feedback.has_value() == false)
            {
                valid = false;
                break;
            }
            const auto feedforward = CholeskySolve(*factor, detail::Scale(qu, T(-1)));
            if (feedforward.has_value() == false || detail::IsFinite(*feedforward) == false)
            {
                valid = false;
                break;
            }
            workspace.Feedforward[k] = *feedforward;
            workspace.Feedback[k] = *feedback;
            const auto kt = DenseTranspose(*feedback);
            const auto quuK = DenseMultiply(quu, *feedback);
            const auto quuk = DenseMultiply(quu, *feedforward);
            vx = detail::Add(detail::Add(qx, DenseMultiply(kt, detail::Add(qu, quuk))), DenseMultiply(DenseTranspose(qux), *feedforward));
            vxx = detail::Symmetric(detail::Add(detail::Add(qxx, DenseMultiply(kt, detail::Add(quuK, qux))), DenseMultiply(DenseTranspose(qux), *feedback)));
            linearChange += DenseDot(qu, *feedforward);
            quadraticChange += T(.5) * DenseDot(*feedforward, quuk);
        }
        bool accepted = false;
        if (valid == true)
        {
            for (T alpha = 1; alpha >= T(1) / T(128); alpha *= T(.5))
            {
                ++result.RolloutEvaluations;
                workspace.TrialStates[0] = initial;
                T cost = 0;
                bool trialValid = true;
                for (std::size_t k = 0; k < horizon; ++k)
                {
                    const auto delta = detail::Subtract(workspace.TrialStates[k], workspace.States[k]);
                    auto& input = workspace.TrialControls[k];
                    input = detail::Add(workspace.Controls[k], detail::Add(detail::Scale(workspace.Feedforward[k], alpha), DenseMultiply(workspace.Feedback[k], delta)));
                    T stage = 0;
                    if (detail::IsFinite(input) == false || model.StageCost(workspace.TrialStates[k], input, stage) == false ||
                        model.Step(workspace.TrialStates[k], input, workspace.TrialStates[k + 1]) == false || detail::IsFinite(workspace.TrialStates[k + 1]) == false)
                    {
                        trialValid = false;
                        break;
                    }
                    cost += stage;
                }
                T terminal = 0;
                const T predicted = -alpha * linearChange - alpha * alpha * quadraticChange;
                if (trialValid && model.TerminalCost(workspace.TrialStates.back(), terminal) && predicted > 0 &&
                    std::isfinite(cost + terminal) && cost + terminal < result.Cost && (result.Cost - cost - terminal) / predicted >= T(1e-4))
                {
                    workspace.States.swap(workspace.TrialStates);
                    workspace.Controls.swap(workspace.TrialControls);
                    result.Cost = cost + terminal;
                    ++result.AcceptedSteps;
                    accepted = true;
                    break;
                }
            }
        }
        regularization = accepted ? std::max(T(1e-12), regularization / T(10)) : regularization * T(10);
        if (regularization > T(1e6))
        {
            result.Status = ControlStatus::LineSearchFailed;
            return result;
        }
    }
    result.Status = ControlStatus::IterationLimit;
    return result;
}
}
