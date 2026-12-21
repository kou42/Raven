#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"
namespace Raven::math::stochastic
{
template <std::floating_point T> struct GaussianProcessConfig
{
    T m_SignalVariance = 1;
    T m_LengthScale = 1;
    T m_NoiseVariance = 0;
    T m_Jitter = 0;
};

template <std::floating_point T> struct GaussianProcessPrediction
{
    T m_Mean = 0;
    T m_LatentVariance = 0;
    T m_ObservationVariance = 0;
};

template <std::floating_point T, std::size_t N, std::size_t D> class GaussianProcess
{
    static_assert(N > 0 && N <= 128 && D > 0);

  public:
    [[nodiscard]] StochasticStatus Fit(const std::array<DenseVector<T, D>, N>& positions,
                                       const DenseVector<T, N>& values, const GaussianProcessConfig<T>& config);
    [[nodiscard]] StochasticResult<GaussianProcessPrediction<T>> Predict(const DenseVector<T, D>& position) const;
    [[nodiscard]] T GetJitter() const;

  private:
    static T Kernel(const DenseVector<T, D>& a, const DenseVector<T, D>& b, const GaussianProcessConfig<T>& config);
    std::array<DenseVector<T, D>, N> m_Positions{};
    DenseMatrix<T, N> m_Factor{};
    DenseVector<T, N> m_Alpha{};
    GaussianProcessConfig<T> m_Config{};
    bool m_IsFitted = false;
};
} // namespace Raven::math::stochastic
#include "Raven/Math/Stochastic/GaussianProcess.inl"
