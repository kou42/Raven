#pragma once
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t N, std::size_t D>
T GaussianProcess<T, N, D>::Kernel(const DenseVector<T, D>& a, const DenseVector<T, D>& b,
                                   const GaussianProcessConfig<T>& config)
{
    T norm = 0;
    for (std::size_t i = 0; i < D; ++i)
    {
        const T difference = a[i] - b[i];
        const T scaled = std::isfinite(difference) ? difference / config.m_LengthScale
                                                   : a[i] / config.m_LengthScale - b[i] / config.m_LengthScale;
        norm = std::hypot(norm, scaled);
    }
    return config.m_SignalVariance * std::exp(T(-.5) * norm * norm);
}

template <std::floating_point T, std::size_t N, std::size_t D>
StochasticStatus GaussianProcess<T, N, D>::Fit(const std::array<DenseVector<T, D>, N>& positions,
                                               const DenseVector<T, N>& values, const GaussianProcessConfig<T>& config)
{
    if (detail::IsFinite(positions) == false || detail::IsFinite(values) == false ||
        std::isfinite(config.m_SignalVariance) == false || std::isfinite(config.m_LengthScale) == false ||
        std::isfinite(config.m_NoiseVariance) == false || std::isfinite(config.m_Jitter) == false ||
        config.m_SignalVariance <= 0 || config.m_LengthScale <= 0 || config.m_NoiseVariance < 0 || config.m_Jitter < 0)
    {
        return StochasticStatus::InvalidInput;
    }
    DenseMatrix<T, N> covariance{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j <= i; ++j)
        {
            covariance[i][j] = Kernel(positions[i], positions[j], config);
            covariance[j][i] = covariance[i][j];
        }
        covariance[i][i] += config.m_NoiseVariance + config.m_Jitter;
    }
    const auto factor = Cholesky(covariance);
    if (factor.has_value() == false)
    {
        return StochasticStatus::EvaluationFailure;
    }
    const auto alpha = CholeskySolve(*factor, values);
    if (alpha.has_value() == false || detail::IsFinite(*alpha) == false)
    {
        return StochasticStatus::EvaluationFailure;
    }
    // fit は完全に成功した場合だけ置き換えます。
    m_Positions = positions;
    m_Factor = *factor;
    m_Alpha = *alpha;
    m_Config = config;
    m_IsFitted = true;
    return StochasticStatus::Success;
}

template <std::floating_point T, std::size_t N, std::size_t D>
StochasticResult<GaussianProcessPrediction<T>> GaussianProcess<T, N, D>::Predict(
    const DenseVector<T, D>& position) const
{
    if (m_IsFitted == false || detail::IsFinite(position) == false)
    {
        return {};
    }
    DenseVector<T, N> cross{};
    for (std::size_t i = 0; i < N; ++i)
    {
        cross[i] = Kernel(position, m_Positions[i], m_Config);
    }
    const auto weights = CholeskySolve(m_Factor, cross);
    if (weights.has_value() == false)
    {
        return {StochasticStatus::EvaluationFailure};
    }
    const T reduction = DenseDot(cross, *weights);
    T variance = m_Config.m_SignalVariance - reduction;
    const T tolerance =
        T(64) * std::numeric_limits<T>::epsilon() * std::max(m_Config.m_SignalVariance, std::abs(reduction));
    if (variance < -tolerance)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    variance = std::max(variance, T(0));
    const T mean = DenseDot(cross, m_Alpha);
    const T observation = variance + m_Config.m_NoiseVariance;
    if (std::isfinite(mean) == false || std::isfinite(observation) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, {mean, variance, observation}};
}

template <std::floating_point T, std::size_t N, std::size_t D> T GaussianProcess<T, N, D>::GetJitter() const
{
    return m_Config.m_Jitter;
}
} // namespace Raven::math::stochastic
