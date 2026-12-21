#pragma once
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t M>
std::optional<CovarianceFactor<T, M>> CovarianceFactor<T, M>::Prepare(DenseMatrix<T, M> covariance, bool isCorrelation)
{
    if (detail::IsFinite(covariance) == false)
    {
        return std::nullopt;
    }
    T scale = 0;
    for (const auto& row : covariance)
    {
        for (T value : row)
        {
            scale = std::max(scale, std::abs(value));
        }
    }
    const T tolerance = T(64) * std::numeric_limits<T>::epsilon() * scale;
    CovarianceFactor result;
    for (std::size_t i = 0; i < M; ++i)
    {
        if (isCorrelation && std::abs(covariance[i][i] - 1) > T(64) * std::numeric_limits<T>::epsilon())
        {
            return std::nullopt;
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            if (std::abs(covariance[i][j] - covariance[j][i]) > tolerance)
            {
                return std::nullopt;
            }
            if (covariance[i][j] != covariance[j][i])
            {
                result.m_WasSymmetrized = true;
                covariance[i][j] = std::midpoint(covariance[i][j], covariance[j][i]);
                covariance[j][i] = covariance[i][j];
            }
        }
    }
    const auto factor = Cholesky(covariance);
    if (factor.has_value() == false)
    {
        return std::nullopt;
    }
    result.m_Lower = *factor;
    return result;
}
template <std::floating_point T, std::size_t M>
StochasticResult<CorrelatedIncrement<T, M>> CovarianceFactor<T, M>::Transform(
    const WienerIncrement<T, M>& increment) const
{
    if (detail::IsValidIncrement(increment) == false)
    {
        return {};
    }
    const auto value = DenseMultiply(m_Lower, increment.m_DeltaW);
    if (detail::IsFinite(value) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, {increment.m_DeltaTime, value}};
}
template <std::floating_point T, std::size_t M> const DenseMatrix<T, M>& CovarianceFactor<T, M>::GetLower() const
{
    return m_Lower;
}
template <std::floating_point T, std::size_t M> bool CovarianceFactor<T, M>::WasSymmetrized() const
{
    return m_WasSymmetrized;
}
} // namespace Raven::math::stochastic
