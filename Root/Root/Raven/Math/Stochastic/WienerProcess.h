#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include <span>

namespace Raven::math::stochastic
{
enum class StochasticStatus
{
    Success,
    InvalidInput,
    EvaluationFailure,
    NonFiniteResult
};

template <typename TValue>
struct StochasticResult
{
    StochasticStatus m_Status = StochasticStatus::InvalidInput;
    TValue m_Value{};
};

// DeltaTime [s], DeltaW [sqrt(s)]。各成分は独立 Wiener 過程です。
template <std::floating_point T, std::size_t M>
struct WienerIncrement
{
    static_assert(M > 0);
    T m_DeltaTime = 0;
    DenseVector<T, M> m_DeltaW{};
};

template <std::floating_point T, std::size_t M, RandomEngine E>
[[nodiscard]] StochasticResult<WienerIncrement<T, M>> DrawWienerIncrement(E& engine, T deltaTime);

template <std::floating_point T, std::size_t M>
[[nodiscard]] StochasticResult<WienerIncrement<T, M>> SumWienerIncrements(std::span<const WienerIncrement<T, M>> increments);

template <std::floating_point T, std::size_t M>
[[nodiscard]] StochasticResult<DenseVector<T, M>> AdvanceWiener(const DenseVector<T, M>& state, const WienerIncrement<T, M>& increment);

namespace detail
{
template <typename TValue> [[nodiscard]] bool IsFinite(const TValue& value);
template <std::floating_point T, std::size_t M> [[nodiscard]] bool IsValidIncrement(const WienerIncrement<T, M>& increment);
}
}

#include "Raven/Math/Stochastic/WienerProcess.inl"
