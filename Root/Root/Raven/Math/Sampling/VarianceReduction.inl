#pragma once
namespace Raven::math
{
namespace detail
{
template <std::floating_point T>
VarianceReductionResult<T> MakeReductionResult(const RunningStatistics<T>& stats, std::size_t evaluations)
{
    VarianceReductionResult<T> result{};
    result.m_Value = *stats.GetMean();
    const auto variance = stats.GetVariance(VarianceKind::Sample);
    if (variance.has_value())
    {
        result.m_StandardError = std::sqrt(*variance / static_cast<T>(stats.GetCount()));
    }
    result.m_EvaluationCount = evaluations;
    return result;
}
} // namespace detail
template <std::floating_point T, RandomEngine E, typename TSample>
stochastic::StochasticResult<VarianceReductionResult<T>> StrictImportanceSampling(E& engine, std::size_t count,
                                                                                  TSample&& sample)
{
    using Status = stochastic::StochasticStatus;
    if (count == 0)
    {
        return {};
    }
    RunningStatistics<T> stats;
    T maxLog = -std::numeric_limits<T>::infinity();
    T sum = 0;
    T squares = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const WeightedSample<T> value = sample(engine);
        if (std::isfinite(value.m_Integrand) == false || std::isfinite(value.m_LogProposal) == false ||
            std::isnan(value.m_LogTarget) || value.m_LogTarget == std::numeric_limits<T>::infinity())
        {
            return {Status::EvaluationFailure};
        }
        const T logWeight = value.m_LogTarget - value.m_LogProposal;
        if (value.m_LogTarget == -std::numeric_limits<T>::infinity())
        {
            stats.Add(0);
            continue;
        }
        if (std::isfinite(logWeight) == false)
        {
            return {Status::NonFiniteResult};
        }
        T contribution = 0;
        if (value.m_Integrand != 0)
        {
            contribution =
                std::copysign(std::exp(logWeight + std::log(std::abs(value.m_Integrand))), value.m_Integrand);
        }
        if (std::isfinite(contribution) == false)
        {
            return {Status::NonFiniteResult};
        }
        stats.Add(contribution);
        if (logWeight > maxLog)
        {
            const T factor = std::exp(maxLog - logWeight);
            sum = sum * factor + 1;
            squares = squares * factor * factor + 1;
            maxLog = logWeight;
        }
        else
        {
            const T weight = std::exp(logWeight - maxLog);
            sum += weight;
            squares += weight * weight;
        }
    }
    auto result = detail::MakeReductionResult(stats, count);
    if (sum > 0)
    {
        result.m_EffectiveSampleSize = sum / squares * sum;
        result.m_MaxRelativeWeight = 1 / sum;
    }
    if (std::isfinite(result.m_Value) == false ||
        (result.m_StandardError && std::isfinite(*result.m_StandardError) == false))
    {
        return {Status::NonFiniteResult};
    }
    return {Status::Success, result};
}
template <std::floating_point T, RandomEngine E, typename TFunction>
stochastic::StochasticResult<VarianceReductionResult<T>> AntitheticUniform(E& engine, std::size_t pairs,
                                                                           TFunction&& function)
{
    using Status = stochastic::StochasticStatus;
    if (pairs == 0 || pairs > std::numeric_limits<std::size_t>::max() / 2)
    {
        return {};
    }
    RunningStatistics<T> stats;
    for (std::size_t i = 0; i < pairs; ++i)
    {
        const T u = Random01<T>(engine);
        const T value = std::midpoint(T(function(u)), T(function(T(1) - u)));
        if (std::isfinite(value) == false)
        {
            return {Status::EvaluationFailure};
        }
        stats.Add(value);
    }
    const auto result = detail::MakeReductionResult(stats, 2 * pairs);
    if (std::isfinite(result.m_Value) == false ||
        (result.m_StandardError && std::isfinite(*result.m_StandardError) == false))
    {
        return {Status::NonFiniteResult};
    }
    return {Status::Success, result};
}
template <std::floating_point T, RandomEngine E, RandomEngine EMain, typename TFunction, typename TControl>
stochastic::StochasticResult<VarianceReductionResult<T>> ControlVariateUniform(E& pilotEngine, EMain& mainEngine,
                                                                               std::size_t pilotCount,
                                                                               std::size_t count, T expectedControl,
                                                                               TFunction&& function, TControl&& control)
{
    using Status = stochastic::StochasticStatus;
    if (pilotCount < 2 || count == 0 || pilotCount > std::numeric_limits<std::size_t>::max() - count ||
        std::isfinite(expectedControl) == false)
    {
        return {};
    }
    T meanX = 0;
    T meanG = 0;
    T cross = 0;
    T variance = 0;
    for (std::size_t i = 0; i < pilotCount; ++i)
    {
        const T u = Random01<T>(pilotEngine);
        const T x = function(u);
        const T g = control(u);
        if (std::isfinite(x) == false || std::isfinite(g) == false)
        {
            return {Status::EvaluationFailure};
        }
        const T dx = x - meanX;
        const T dg = g - meanG;
        meanX += dx / static_cast<T>(i + 1);
        meanG += dg / static_cast<T>(i + 1);
        cross += dx * (g - meanG);
        variance += dg * (g - meanG);
    }
    const T beta = variance > 0 ? cross / variance : T(0);
    if (std::isfinite(beta) == false || std::isfinite(variance) == false)
    {
        return {Status::NonFiniteResult};
    }
    RunningStatistics<T> stats;
    for (std::size_t i = 0; i < count; ++i)
    {
        const T u = Random01<T>(mainEngine);
        const T value = function(u) - beta * (control(u) - expectedControl);
        if (std::isfinite(value) == false)
        {
            return {Status::EvaluationFailure};
        }
        stats.Add(value);
    }
    auto result = detail::MakeReductionResult(stats, pilotCount + count);
    result.m_ControlCoefficient = beta;
    if (std::isfinite(result.m_Value) == false ||
        (result.m_StandardError && std::isfinite(*result.m_StandardError) == false))
    {
        return {Status::NonFiniteResult};
    }
    return {Status::Success, result};
}
} // namespace Raven::math
