#pragma once
#include "Raven/Math/Stochastic/BrownianBridge.h"
#include "Raven/Math/Stochastic/EulerMaruyama.h"

namespace Raven::math::stochastic
{
enum class AdaptiveStatus
{
    Success,
    InvalidInput,
    EvaluationFailure,
    NonFiniteResult,
    StepTooSmall,
    StepLimit
};

template <std::floating_point T> struct AdaptiveSDEConfig
{
    T m_MaxStep = T(.25);
    T m_MinStep = T(1.0 / 65536);
    T m_AbsoluteTolerance = T(.01);
    T m_RelativeTolerance = T(.01);
    std::size_t m_MaxDepth = 20;
    std::size_t m_MaxCandidates = 1000000;
};

template <std::floating_point T, std::size_t N, std::size_t M> struct AdaptiveSDEResult
{
    AdaptiveStatus m_Status = AdaptiveStatus::InvalidInput;
    StochasticState<T, N> m_Value{};
    DenseVector<T, M> m_TotalWiener{};
    std::size_t m_Accepted = 0;
    std::size_t m_Rejected = 0;
    std::size_t m_Candidates = 0;
};

// model は候補評価を繰り返しても同じ結果を返す必要があります。
template <typename TModel, std::floating_point T, std::size_t N, std::size_t M, RandomEngine E>
    requires ItoModel<TModel, T, N, M>
[[nodiscard]] AdaptiveSDEResult<T, N, M> AdaptiveEulerMaruyama(const TModel& model, E& engine,
                                                               StochasticState<T, N> initial, T endTime,
                                                               const AdaptiveSDEConfig<T>& config);
} // namespace Raven::math::stochastic
#include "Raven/Math/Stochastic/AdaptiveEulerMaruyama.inl"
