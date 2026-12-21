#pragma once

namespace Raven::math::stochastic
{
namespace detail
{
template <typename TValue>
bool IsFinite(const TValue& value)
{
    if constexpr (std::floating_point<TValue>)
    {
        return std::isfinite(value);
    }
    else
    {
        for (const auto& item : value)
        {
            if (IsFinite(item) == false)
            {
                return false;
            }
        }
        return true;
    }
}

template <std::floating_point T, std::size_t M>
bool IsValidIncrement(const WienerIncrement<T, M>& increment)
{
    if (std::isfinite(increment.m_DeltaTime) == false || increment.m_DeltaTime < 0 || IsFinite(increment.m_DeltaW) == false)
    {
        return false;
    }
    return increment.m_DeltaTime != 0 || increment.m_DeltaW == DenseVector<T, M>{};
}
}

template <std::floating_point T, std::size_t M, RandomEngine E>
StochasticResult<WienerIncrement<T, M>> DrawWienerIncrement(E& engine, T deltaTime)
{
    if (std::isfinite(deltaTime) == false || deltaTime < 0)
    {
        return {};
    }
    WienerIncrement<T, M> increment{deltaTime, {}};
    if (deltaTime > 0)
    {
        const T deviation = std::sqrt(deltaTime);
        // 1 成分につき既存正規分布を一度呼ぶため、caller が乱数消費順を再現できます。
        for (T& component : increment.m_DeltaW)
        {
            component = deviation * SampleNormal<T>(engine, T(0), T(1));
        }
    }
    if (detail::IsFinite(increment.m_DeltaW) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, increment};
}

template <std::floating_point T, std::size_t M>
StochasticResult<WienerIncrement<T, M>> SumWienerIncrements(std::span<const WienerIncrement<T, M>> increments)
{
    if (increments.empty())
    {
        return {};
    }
    WienerIncrement<T, M> sum{};
    for (const auto& increment : increments)
    {
        if (detail::IsValidIncrement(increment) == false)
        {
            return {};
        }
        // 粗い刻みを細かい刻みと同じ Brownian path に結合します。
        sum.m_DeltaTime += increment.m_DeltaTime;
        for (std::size_t i = 0; i < M; ++i)
        {
            sum.m_DeltaW[i] += increment.m_DeltaW[i];
        }
    }
    if (std::isfinite(sum.m_DeltaTime) == false || detail::IsFinite(sum.m_DeltaW) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, sum};
}

template <std::floating_point T, std::size_t M>
StochasticResult<DenseVector<T, M>> AdvanceWiener(const DenseVector<T, M>& state, const WienerIncrement<T, M>& increment)
{
    if (detail::IsFinite(state) == false || detail::IsValidIncrement(increment) == false)
    {
        return {};
    }
    if (increment.m_DeltaTime == 0)
    {
        return {StochasticStatus::Success, state};
    }
    DenseVector<T, M> next{};
    for (std::size_t i = 0; i < M; ++i)
    {
        next[i] = state[i] + increment.m_DeltaW[i];
    }
    if (detail::IsFinite(next) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, next};
}
}
