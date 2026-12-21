#pragma once
namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T, std::size_t N, std::size_t M, RandomEngine E>
    requires ItoModel<TModel, T, N, M>
AdaptiveSDEResult<T, N, M> AdaptiveEulerMaruyama(const TModel& model, E& engine, StochasticState<T, N> initial,
                                                 T endTime, const AdaptiveSDEConfig<T>& config)
{
    AdaptiveSDEResult<T, N, M> result{};
    if (std::isfinite(initial.m_Time) == false || detail::IsFinite(initial.m_State) == false ||
        std::isfinite(endTime) == false || endTime < initial.m_Time || std::isfinite(config.m_MaxStep) == false ||
        std::isfinite(config.m_MinStep) == false || std::isfinite(config.m_AbsoluteTolerance) == false ||
        std::isfinite(config.m_RelativeTolerance) == false || config.m_MinStep <= 0 ||
        config.m_MaxStep < config.m_MinStep || config.m_AbsoluteTolerance <= 0 || config.m_RelativeTolerance < 0 ||
        config.m_MaxDepth > 20 || config.m_MaxCandidates == 0)
    {
        return result;
    }
    auto current = initial;
    struct Pending
    {
        WienerIncrement<T, M> m_Increment;
        std::size_t m_Depth;
    };
    std::array<Pending, 21> stack{};
    while (current.m_Time < endTime)
    {
        if (result.m_Candidates >= config.m_MaxCandidates)
        {
            result.m_Status = AdaptiveStatus::StepLimit;
            return result;
        }
        const T rootEnd = std::min(endTime, current.m_Time + std::min(config.m_MaxStep, endTime - current.m_Time));
        const T h = rootEnd - current.m_Time;
        if (std::isfinite(h) == false || h <= 0)
        {
            result.m_Status = AdaptiveStatus::StepTooSmall;
            return result;
        }
        const auto root = DrawWienerIncrement<T, M>(engine, h);
        if (root.m_Status != StochasticStatus::Success)
        {
            result.m_Status = AdaptiveStatus::NonFiniteResult;
            return result;
        }
        for (std::size_t i = 0; i < M; ++i)
        {
            result.m_TotalWiener[i] += root.m_Value.m_DeltaW[i];
        }
        std::size_t count = 1;
        stack[0] = {root.m_Value, 0};
        while (count > 0)
        {
            if (result.m_Candidates >= config.m_MaxCandidates)
            {
                result.m_Status = AdaptiveStatus::StepLimit;
                return result;
            }
            ++result.m_Candidates;
            const Pending candidate = stack[--count];
            const T half = candidate.m_Increment.m_DeltaTime / 2;
            if (half <= 0 || current.m_Time + half <= current.m_Time)
            {
                result.m_Status = AdaptiveStatus::StepTooSmall;
                return result;
            }
            const auto children = SampleBrownianBridge(engine, candidate.m_Increment, half);
            if (children.m_Status != StochasticStatus::Success)
            {
                result.m_Status = AdaptiveStatus::NonFiniteResult;
                return result;
            }
            const auto full = EulerMaruyamaStep(model, current.m_Time, current.m_State, candidate.m_Increment);
            const auto left = EulerMaruyamaStep(model, current.m_Time, current.m_State, children.m_Value.m_Left);
            if (full.m_Status != StochasticStatus::Success || left.m_Status != StochasticStatus::Success)
            {
                result.m_Status = full.m_Status == StochasticStatus::EvaluationFailure ||
                                          left.m_Status == StochasticStatus::EvaluationFailure
                                      ? AdaptiveStatus::EvaluationFailure
                                      : AdaptiveStatus::NonFiniteResult;
                return result;
            }
            const auto right =
                EulerMaruyamaStep(model, left.m_Value.m_Time, left.m_Value.m_State, children.m_Value.m_Right);
            if (right.m_Status != StochasticStatus::Success)
            {
                result.m_Status = right.m_Status == StochasticStatus::EvaluationFailure
                                      ? AdaptiveStatus::EvaluationFailure
                                      : AdaptiveStatus::NonFiniteResult;
                return result;
            }
            T error = 0;
            for (std::size_t i = 0; i < N; ++i)
            {
                const T scale = config.m_AbsoluteTolerance +
                                config.m_RelativeTolerance *
                                    std::max(std::abs(current.m_State[i]), std::abs(right.m_Value.m_State[i]));
                if (std::isfinite(scale) == false)
                {
                    result.m_Status = AdaptiveStatus::NonFiniteResult;
                    return result;
                }
                error = std::max(error, std::abs(full.m_Value.m_State[i] - right.m_Value.m_State[i]) / scale);
            }
            if (error <= 1 && std::isfinite(error))
            {
                current = right.m_Value;
                ++result.m_Accepted;
            }
            else
            {
                ++result.m_Rejected;
                if (half < config.m_MinStep || candidate.m_Depth >= config.m_MaxDepth)
                {
                    result.m_Status = AdaptiveStatus::StepTooSmall;
                    return result;
                }
                // 右子を先に積むことで左から処理し、棄却済みの増分を抽選し直しません。
                stack[count++] = {children.m_Value.m_Right, candidate.m_Depth + 1};
                stack[count++] = {children.m_Value.m_Left, candidate.m_Depth + 1};
            }
        }
        current.m_Time = rootEnd;
    }
    if (detail::IsFinite(result.m_TotalWiener) == false)
    {
        result.m_Status = AdaptiveStatus::NonFiniteResult;
        return result;
    }
    result.m_Value = current;
    result.m_Status = AdaptiveStatus::Success;
    return result;
}
} // namespace Raven::math::stochastic
